module;
module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio;
using namespace hg;

OfflineDevice::OfflineDevice(const dsp::BlockFormat format_) :
	_format(format_) {
	::hg::assertrt(dsp::isValid(_format));
}

Vector<f32> OfflineDevice::render(ref<BlockSource> source_, const u32 blocks_) {
	const auto size = std::size_t { _format.blockSize };
	const auto frames = size * blocks_;

	auto result = Vector<f32>(frames * _format.channels);
	auto block = Vector<f32>(size * _format.channels);

	for (auto at = 0uz; at < frames; at += size) {
		source_.render({ .format = _format }, block);

		// Planar per block into planar over the whole result
		for (auto channel = 0uz; channel < _format.channels; ++channel) {
			const auto samples = std::span { block }.subspan(channel * size, size);
			std::ranges::copy(samples, result.begin() + static_cast<std::ptrdiff_t>(channel * frames + at));
		}
	}
	return result;
}

/**/

FramePacer::FramePacer(const u32 sampleRate_, const AudioClock::time_point start_) noexcept :
	_sampleRate(sampleRate_),
	_start(start_) {
	::hg::assertrt(_sampleRate > 0u);
}

u32 FramePacer::due(const AudioClock::time_point now_, const u32 limit_) noexcept {
	// Whole seconds apart from the rest, as nanoseconds times rate overflows within days
	const auto elapsed = std::max(now_ - _start, AudioClock::duration::zero());
	const auto seconds = std::chrono::floor<std::chrono::seconds>(elapsed);
	const auto rest = std::chrono::nanoseconds { elapsed - seconds };

	const auto total = static_cast<u64>(seconds.count()) * _sampleRate +
		static_cast<u64>(rest.count()) * _sampleRate / std::nano::den;
	if (total <= _counted) {
		return 0u;
	}

	const auto owed = total - _counted;
	_counted = total;
	return static_cast<u32>(std::min<u64>(owed, limit_));
}

AudioClock::time_point FramePacer::next(const u32 frames_) const noexcept {
	const auto target = _counted + frames_;
	const auto seconds = std::chrono::seconds { target / _sampleRate };
	// Rounded up, so that the frames are due at the returned time
	const auto rest = std::chrono::nanoseconds {
		(target % _sampleRate * std::nano::den + _sampleRate - 1u) / _sampleRate
	};
	return _start + std::chrono::ceil<AudioClock::duration>(seconds + rest);
}

/**/

PacedNullDevice::PacedNullDevice(const DeviceFormat format_) :
	_format(format_) {
	::hg::assertrt(_format.sampleRate > 0u && _format.channels > 0u);
}

void PacedNullDevice::enterThread() {}

void PacedNullDevice::leaveThread() noexcept {}

Result<Vector<OutputDeviceInfo>, DeviceError> PacedNullDevice::enumerate() {
	return {};
}

bool PacedNullDevice::takeDefaultChanged() noexcept {
	return false;
}

void PacedNullDevice::setRate(const u32 sampleRate_) noexcept {
	::hg::assertrt(_buffer.empty() && sampleRate_ > 0u);
	_format.sampleRate = sampleRate_;
}

Result<DeviceFormat, DeviceError> PacedNullDevice::open(const ptr<const OutputDeviceId>) {
	_buffer.resize(std::size_t { framesIn(limit) } * _format.channels);
	return _format;
}

Result<void, DeviceError> PacedNullDevice::start() {
	::hg::assertrt(not _buffer.empty());
	_pacer.emplace(_format.sampleRate, AudioClock::now());
	return {};
}

void PacedNullDevice::close() noexcept {
	_pacer.reset();
	_buffer.clear();
}

DeviceWake PacedNullDevice::wait() noexcept {
	if (not _pacer.has_value()) {
		_wake.acquire();

	} else if (not _wake.try_acquire_until(_pacer->next(framesIn(period)))) {
		return DeviceWake::ePeriod;
	}

	// Several wakes are one
	while (_wake.try_acquire()) {}
	return DeviceWake::eWoken;
}

void PacedNullDevice::wake() noexcept {
	_wake.release();
}

Result<std::span<f32>, DeviceError> PacedNullDevice::acquire() noexcept {
	if (not _pacer.has_value()) {
		return std::span<f32> {};
	}

	const auto frames = _pacer->due(AudioClock::now(), framesIn(limit));
	return std::span { _buffer }.first(std::size_t { frames } * _format.channels);
}

Result<void, DeviceError> PacedNullDevice::release(const u32) noexcept {
	return {};
}

std::chrono::nanoseconds PacedNullDevice::queued() noexcept {
	return {};
}

u32 PacedNullDevice::framesIn(const std::chrono::milliseconds duration_) const noexcept {
	return static_cast<u32>(static_cast<u64>(_format.sampleRate) * static_cast<u64>(duration_.count()) / std::milli::den);
}
