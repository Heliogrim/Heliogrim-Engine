module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

#include <Audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <objbase.h>
#include <wrl/client.h>
#include <wrl/implements.h>

// emits the definitions of the property keys; only this unit does that
#define INITGUID
#include <functiondiscoverykeys_devpkey.h>
#include <Engine.Common/String/Utf8String.hpp>

module Support.Audio.Win32;

import Engine.Asserts;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::audio;
using namespace hg;
using Microsoft::WRL::ComPtr;

namespace {
	// a stream which signals nothing for this long counts as lost
	constexpr std::chrono::milliseconds waitTimeout = std::chrono::seconds { 2 };

	struct CoTaskMemDeleter {
		template <typename Ty_>
		void operator()(const ptr<Ty_> memory_) const noexcept {
			::CoTaskMemFree(memory_);
		}
	};

	template <typename Ty_>
	using CoTaskMem = std::unique_ptr<Ty_, CoTaskMemDeleter>;

	// COM for the length of one call; a thread which already has another apartment is used as is
	class ComScope final {
	public:
		ComScope() noexcept :
			result(::CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}

		ComScope(ref<const ComScope>) = delete;

		~ComScope() noexcept {
			if (SUCCEEDED(result)) {
				::CoUninitialize();
			}
		}

	public:
		const HRESULT result;
	};

	// counted by COM and owner of the flag, so a late callback stays safe
	class DefaultNotification final :
		public Microsoft::WRL::RuntimeClass<
			Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
			IMMNotificationClient
		> {
	private:
		std::atomic<bool> _changed = false;

	public:
		HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override {
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
			const EDataFlow flow_,
			const ERole role_,
			LPCWSTR
		) override {
			if (flow_ == eRender && role_ == eConsole) {
				_changed.store(true, std::memory_order::relaxed);
			}
			return S_OK;
		}

		HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
			return S_OK;
		}

	public:
		[[nodiscard]] bool take() noexcept {
			return _changed.exchange(false, std::memory_order::relaxed);
		}
	};

	class WasapiDevice final :
		public OutputDevice {
	public:
		WasapiDevice();

		~WasapiDevice() override;

	private:
		// both reset themselves and live as long as the device
		HANDLE _streamEvent;
		HANDLE _wakeEvent;

		bool _comInitialised = false;
		HANDLE _mmcss = nullptr;

		ComPtr<IMMDeviceEnumerator> _enumerator;
		ComPtr<DefaultNotification> _notification;
		bool _registered = false;

		ComPtr<IAudioClient> _client;
		ComPtr<IAudioRenderClient> _render;
		ComPtr<IAudioClock> _clock;

		u32 _sampleRate = 0;
		u32 _channels = 0;
		u32 _bufferFrames = 0;
		u64 _frequency = 0;

		u32 _acquired = 0;
		u64 _written = 0;

		// the last failed call; logged by the next open or close, as the stream calls may not log
		HRESULT _failure = S_OK;

		// what was logged last, so that retries repeat no line; both are forgotten once frames are released
		HRESULT _loggedFailure = S_OK;
		std::tuple<u32, REFERENCE_TIME, u32, u32> _loggedBuffer {};

	public:
		void enterThread() override;

		void leaveThread() noexcept override;

	public:
		[[nodiscard]] Result<Vector<OutputDeviceInfo>, DeviceError> enumerate() override;

		bool takeDefaultChanged() noexcept override;

	public:
		Result<DeviceFormat, DeviceError> open(const ptr<const OutputDeviceId> id_) override;

		Result<void, DeviceError> start() override;

		void close() noexcept override;

	public:
		DeviceWake wait() noexcept override;

		void wake() noexcept override;

	public:
		Result<std::span<f32>, DeviceError> acquire() noexcept override;

		Result<void, DeviceError> release(const u32 frames_) noexcept override;

		std::chrono::nanoseconds queued() noexcept override;

	private:
		[[nodiscard]] Result<DeviceFormat, DeviceError> openStream(const ptr<const OutputDeviceId> id_);

		void watchDefaultDevice();

	private:
		[[nodiscard]] bool failed(const HRESULT result_) noexcept;

		void logFailure() noexcept;
	};

	[[nodiscard]] HANDLE makeEvent();

	// empty on failure
	[[nodiscard]] std::wstring idOf(ref<IMMDevice> device_);

	[[nodiscard]] String toBytes(const ptr<const wchar_t> text_);

	// empty for an id which cannot name a device
	[[nodiscard]] Opt<std::wstring> toWide(ref<const OutputDeviceId> id_);
}

uptr<OutputDevice> hg::engine::audio::makeWasapiDevice() {
	return make_uptr<WasapiDevice>();
}

/**/

WasapiDevice::WasapiDevice() :
	_streamEvent(makeEvent()),
	_wakeEvent(makeEvent()) {}

WasapiDevice::~WasapiDevice() {
	::CloseHandle(_wakeEvent);
	::CloseHandle(_streamEvent);
}

void WasapiDevice::enterThread() {
	// apartments are per thread: this one pumps no messages, so it does not join the STAs that OLE needs elsewhere
	const auto result = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	_comInitialised = SUCCEEDED(result);
	if (not _comInitialised) {
		Logger::error("WASAPI: COM is not available ({:#010x})", static_cast<u32>(result));
	}

	auto taskIndex = DWORD {};
	_mmcss = ::AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
	if (_mmcss == nullptr) {
		Logger::warn("WASAPI: no 'Pro Audio' thread priority (error {})", static_cast<u32>(::GetLastError()));
	}
}

void WasapiDevice::leaveThread() noexcept {
	close();

	if (_registered) {
		_enumerator->UnregisterEndpointNotificationCallback(_notification.Get());
		_registered = false;
	}
	_notification.Reset();
	_enumerator.Reset();

	if (_mmcss != nullptr) {
		::AvRevertMmThreadCharacteristics(_mmcss);
		_mmcss = nullptr;
	}

	if (_comInitialised) {
		::CoUninitialize();
		_comInitialised = false;
	}
}

Result<Vector<OutputDeviceInfo>, DeviceError> WasapiDevice::enumerate() {
	// declared first, so every COM object below is released before COM is
	const auto com = ComScope {};
	if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) {
		return Unexpected { DeviceError::eFailed };
	}

	auto enumerator = ComPtr<IMMDeviceEnumerator> {};
	if (FAILED(
		::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))
	)) {
		return Unexpected { DeviceError::eFailed };
	}

	auto defaultId = std::wstring {};
	auto defaultDevice = ComPtr<IMMDevice> {};
	const auto defaultResult = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &defaultDevice);
	if (SUCCEEDED(defaultResult)) {
		defaultId = idOf(*defaultDevice.Get());

	} else if (defaultResult != E_NOTFOUND) {
		return Unexpected { DeviceError::eFailed };
	}

	auto collection = ComPtr<IMMDeviceCollection> {};
	auto count = UINT {};
	if (
		FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)) ||
		FAILED(collection->GetCount(&count))
	) {
		return Unexpected { DeviceError::eFailed };
	}

	auto listed = Vector<OutputDeviceInfo> {};
	for (auto index = UINT { 0 }; index < count; ++index) {
		auto device = ComPtr<IMMDevice> {};
		auto properties = ComPtr<IPropertyStore> {};
		// an endpoint may vanish while it is read; it is left out
		if (
			FAILED(collection->Item(index, &device)) ||
			FAILED(device->OpenPropertyStore(STGM_READ, &properties))
		) {
			continue;
		}

		const auto id = idOf(*device.Get());
		auto value = PROPVARIANT {};
		const auto clear = std::unique_ptr<PROPVARIANT, decltype(&::PropVariantClear)> { &value, &::PropVariantClear };
		if (id.empty() || FAILED(properties->GetValue(PKEY_Device_FriendlyName, &value))) {
			continue;
		}

		auto name = value.vt == VT_LPWSTR ? toBytes(value.pwszVal) : String {};

		listed.push_back(
			OutputDeviceInfo {
				.id = { toBytes(id.c_str()) },
				.name = std::move(name),
				.isDefault = id == defaultId
			}
		);
	}

	return listed;
}

bool WasapiDevice::takeDefaultChanged() noexcept {
	return _notification != nullptr && _notification->take();
}

Result<DeviceFormat, DeviceError> WasapiDevice::open(const ptr<const OutputDeviceId> id_) {
	::hg::assertd(_client == nullptr);
	logFailure();

	auto format = openStream(id_);
	if (not format.has_value()) {
		close();
	}
	return format;
}

Result<void, DeviceError> WasapiDevice::start() {
	// one buffer of silence, so the device does not start on an empty one
	auto data = ptr<BYTE> {};
	if (
		failed(_render->GetBuffer(_bufferFrames, &data)) ||
		failed(_render->ReleaseBuffer(_bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT))
	) {
		return Unexpected { DeviceError::eFailed };
	}

	_written += _bufferFrames;

	if (failed(_client->Start())) {
		return Unexpected { DeviceError::eFailed };
	}

	return {};
}

void WasapiDevice::close() noexcept {
	if (_client != nullptr) {
		_client->Stop();
	}

	_clock.Reset();
	_render.Reset();
	_client.Reset();

	_acquired = 0;
	_written = 0;

	logFailure();
}

DeviceWake WasapiDevice::wait() noexcept {
	const HANDLE events[] { _streamEvent, _wakeEvent };
	const auto result = ::WaitForMultipleObjects(2, events, FALSE, static_cast<DWORD>(waitTimeout.count()));

	if (result == WAIT_OBJECT_0) {
		return DeviceWake::ePeriod;
	}

	if (result == WAIT_OBJECT_0 + 1) {
		return DeviceWake::eWoken;
	}

	if (result == WAIT_FAILED) {
		_failure = HRESULT_FROM_WIN32(::GetLastError());

	} else if (result == WAIT_TIMEOUT) {
		_failure = HRESULT_FROM_WIN32(WAIT_TIMEOUT);
	}
	return DeviceWake::eLost;
}

void WasapiDevice::wake() noexcept {
	::SetEvent(_wakeEvent);
}

Result<std::span<f32>, DeviceError> WasapiDevice::acquire() noexcept {
	auto padding = UINT32 {};
	if (failed(_client->GetCurrentPadding(&padding))) {
		return Unexpected { DeviceError::eFailed };
	}

	const auto frames = _bufferFrames - padding;
	if (frames == 0) {
		return std::span<f32> {};
	}

	auto data = ptr<BYTE> {};
	if (failed(_render->GetBuffer(frames, &data))) {
		return Unexpected { DeviceError::eFailed };
	}

	_acquired = frames;

	return std::span<f32> { reinterpret_cast<ptr<f32>>(data), static_cast<std::size_t>(frames) * _channels };
}

Result<void, DeviceError> WasapiDevice::release(const u32 frames_) noexcept {
	if (_acquired == 0) {
		return {};
	}

	_acquired = 0;

	if (failed(_render->ReleaseBuffer(frames_, 0))) {
		return Unexpected { DeviceError::eFailed };
	}

	_written += frames_;
	if (frames_ > 0) {
		_loggedFailure = S_OK;
		_loggedBuffer = {};
	}
	return {};
}

std::chrono::nanoseconds WasapiDevice::queued() noexcept {
	auto position = UINT64 {};
	auto positionAt = UINT64 {};
	if (failed(_clock->GetPosition(&position, &positionAt))) {
		return std::chrono::nanoseconds::zero();
	}

	auto counter = LARGE_INTEGER {};
	auto counterFrequency = LARGE_INTEGER {};
	::QueryPerformanceCounter(&counter);
	::QueryPerformanceFrequency(&counterFrequency);

	// GetPosition reports the counter in units of 100 ns, not in ticks
	const auto now = durationOf(
		static_cast<u64>(counter.QuadPart),
		static_cast<u64>(counterFrequency.QuadPart)
	).count() / 100;

	return queuedTime(
		{
			.written = _written,
			.sampleRate = _sampleRate,
			.position = position,
			.frequency = _frequency,
			.positionAt = positionAt,
			.now = static_cast<u64>(now)
		}
	);
}

Result<DeviceFormat, DeviceError> WasapiDevice::openStream(const ptr<const OutputDeviceId> id_) {
	if (_enumerator == nullptr && failed(
		::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&_enumerator))
	)) {
		return Unexpected { DeviceError::eFailed };
	}

	// before the default device is read, so no change between the two gets lost
	watchDefaultDevice();

	auto device = ComPtr<IMMDevice> {};
	auto found = E_NOTFOUND;
	if (id_ == nullptr) {
		found = _enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);

	} else if (const auto wide = toWide(*id_)) {
		found = _enumerator->GetDevice(wide->c_str(), &device);
		// a text which is no device id at all is an unknown one too
		if (found == E_INVALIDARG) {
			found = E_NOTFOUND;
		}
	}

	if (found == E_NOTFOUND) {
		return Unexpected { DeviceError::eNoDevice };
	}

	if (failed(found)) {
		return Unexpected { DeviceError::eFailed };
	}

	if (failed(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, IID_PPV_ARGS_Helper(&_client)))) {
		return Unexpected { DeviceError::eFailed };
	}

	auto mixFormat = ptr<WAVEFORMATEX> {};
	if (failed(_client->GetMixFormat(&mixFormat))) {
		return Unexpected { DeviceError::eFailed };
	}

	const auto mixMemory = CoTaskMem<WAVEFORMATEX> { mixFormat };

	auto fields = MixFormat {
		.formatTag = mixFormat->wFormatTag,
		.channels = mixFormat->nChannels,
		.sampleRate = static_cast<u32>(mixFormat->nSamplesPerSec),
		.bitsPerSample = mixFormat->wBitsPerSample,
		.extraSize = mixFormat->cbSize
	};
	if (
		mixFormat->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
		mixFormat->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)
	) {
		fields.subFormat = std::bit_cast<std::array<u8, 16>>(
			reinterpret_cast<ptr<const WAVEFORMATEXTENSIBLE>>(mixFormat)->SubFormat
		);
	}

	const auto format = parseMixFormat(fields);
	if (not format.has_value()) {
		return format;
	}

	auto frames = UINT32 {};
	auto frequency = UINT64 {};
	auto period = REFERENCE_TIME {};
	if (
		failed(
			_client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, mixFormat, nullptr)
		) ||
		failed(_client->SetEventHandle(_streamEvent)) ||
		failed(_client->GetBufferSize(&frames)) ||
		failed(_client->GetDevicePeriod(&period, nullptr)) ||
		failed(_client->GetService(IID_PPV_ARGS(&_render))) ||
		failed(_client->GetService(IID_PPV_ARGS(&_clock))) ||
		failed(_clock->GetFrequency(&frequency))
	) {
		return Unexpected { DeviceError::eFailed };
	}

	_sampleRate = format->sampleRate;
	_channels = format->channels;
	_bufferFrames = frames;
	_frequency = frequency;

	const auto buffer = std::tuple { _bufferFrames, period, _sampleRate, _channels };
	if (std::exchange(_loggedBuffer, buffer) != buffer) {
		// REFERENCE_TIME counts units of 100 ns
		Logger::info(
			"WASAPI: buffer of {} frames, period of {} us, {} Hz, {} channels",
			_bufferFrames,
			period / 10,
			_sampleRate,
			_channels
		);
	}
	return format;
}

void WasapiDevice::watchDefaultDevice() {
	// a failed registration is not tried again, the client stays as the mark of the attempt
	if (_notification != nullptr) {
		return;
	}

	_notification = Microsoft::WRL::Make<DefaultNotification>();
	const auto result = _notification != nullptr
		? _enumerator->RegisterEndpointNotificationCallback(_notification.Get())
		: E_OUTOFMEMORY;
	_registered = SUCCEEDED(result);

	if (not _registered) {
		Logger::warn(
			"WASAPI: a change of the default device will not be noticed ({:#010x})",
			static_cast<u32>(result)
		);
	}
}

bool WasapiDevice::failed(const HRESULT result_) noexcept {
	if (SUCCEEDED(result_)) {
		return false;
	}

	_failure = result_;
	return true;
}

void WasapiDevice::logFailure() noexcept {
	if (FAILED(_failure) && _failure != _loggedFailure) {
		Logger::warn("WASAPI: a call failed ({:#010x})", static_cast<u32>(_failure));
		_loggedFailure = _failure;
	}
	_failure = S_OK;
}

/**/

namespace {
	HANDLE makeEvent() {
		const auto event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
		if (event == nullptr) {
			::hg::panic("Failed to create an event of the WASAPI device");
		}
		return event;
	}

	std::wstring idOf(ref<IMMDevice> device_) {
		auto id = LPWSTR {};
		if (FAILED(device_.GetId(&id))) {
			return {};
		}

		const auto memory = CoTaskMem<wchar_t> { id };
		return std::wstring { id };
	}

	String toBytes(const ptr<const wchar_t> text_) {
		// without flags an unpaired surrogate becomes U+FFFD instead of an error
		const auto size = ::WideCharToMultiByte(CP_UTF8, 0, text_, -1, nullptr, 0, nullptr, nullptr);
		if (size <= 1) {
			return {};
		}

		auto bytes = String(static_cast<std::size_t>(size), '\0');
		::WideCharToMultiByte(CP_UTF8, 0, text_, -1, bytes.data(), size, nullptr, nullptr);
		bytes.pop_back();
		return bytes;
	}

	Opt<std::wstring> toWide(ref<const OutputDeviceId> id_) {
		const auto text = fromByteString(id_.value);
		if (not text) {
			return {};
		}

		const auto path = pathFromUtf8(*text);
		if (not path) {
			return {};
		}

		return path->native();
	}
}
