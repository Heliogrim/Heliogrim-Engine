#pragma once

#include <gtest/gtest.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Audio.Runtime;
import Engine.Common;
import std;
#endif

namespace hg::test {
	/**
	 * Output device without hardware: records what the driver does with it, fails on request and fails the test on a call order that
	 * `OutputDevice` does not allow. Device thread only, but `enumerate` and `wake`.
	 */
	class FakeDevice final :
		public engine::audio::OutputDevice {
	public:
		enum class Call : u8 {
			eEnterThread,
			eLeaveThread,
			eOpen,
			eStart,
			eClose
		};

	public:
		engine::audio::DeviceFormat format { .sampleRate = 48000u, .channels = 2u };
		/** Handed out per `acquire` */
		u32 frames = 512u;
		std::chrono::nanoseconds latency {};
		Vector<engine::audio::OutputDeviceInfo> devices;

		Opt<engine::audio::DeviceError> openError;
		Opt<engine::audio::DeviceError> startError;
		/** The next `release` only */
		Opt<engine::audio::DeviceError> releaseError;
		/** Every n-th `acquire` fails; 0 for never */
		u32 failingAcquire = 0u;

		/** The next `wait` only */
		bool lost = false;
		bool defaultChanged = false;
		/** `wait` returns only after `wake` */
		bool blocking = false;

		std::function<void()> onWait;
		std::function<void()> onStart;

		u32 wakes = 0u;
		Vector<Call> calls;
		/** Every released frame, interleaved */
		Vector<f32> output;

	private:
		bool _entered = false;
		bool _isOpen = false;
		bool _started = false;

		/** As handed out by the last `open` */
		engine::audio::DeviceFormat _handed {};
		Vector<f32> _buffer;
		/** Frames of the outstanding `acquire` */
		Opt<std::size_t> _held {};
		u32 _acquires = 0u;

		std::counting_semaphore<> _wake { 0 };

	public:
		void enterThread() override {
			calls.push_back(Call::eEnterThread);
			_entered = true;
		}

		void leaveThread() noexcept override {
			calls.push_back(Call::eLeaveThread);
			require(_entered && not _isOpen, "leaveThread while open or not entered");
			_entered = false;
		}

	public:
		[[nodiscard]] Result<Vector<engine::audio::OutputDeviceInfo>, engine::audio::DeviceError> enumerate() override {
			return devices;
		}

		bool takeDefaultChanged() noexcept override {
			require(_entered, "takeDefaultChanged outside the thread");
			return std::exchange(defaultChanged, false);
		}

	public:
		Result<engine::audio::DeviceFormat, engine::audio::DeviceError> open(const ptr<const engine::audio::OutputDeviceId>) override {
			calls.push_back(Call::eOpen);
			require(_entered && not _isOpen, "open while open or not entered");
			if (openError) {
				return Unexpected { *openError };
			}

			_isOpen = true;
			_handed = format;
			_buffer.resize(std::size_t { frames } * format.channels);
			return format;
		}

		Result<void, engine::audio::DeviceError> start() override {
			calls.push_back(Call::eStart);
			require(_entered && _isOpen && not _started, "start without open, twice or not entered");
			if (onStart) {
				onStart();
			}
			if (startError) {
				return Unexpected { *startError };
			}

			_started = true;
			return {};
		}

		void close() noexcept override {
			calls.push_back(Call::eClose);
			require(_entered, "close outside the thread");
			_isOpen = false;
			_started = false;
			_held.reset();
		}

	public:
		engine::audio::DeviceWake wait() noexcept override {
			require(_entered && _started, "wait while not started");
			if (onWait) {
				onWait();
			}

			if (blocking) {
				_wake.acquire();
				return engine::audio::DeviceWake::eWoken;
			}

			return std::exchange(lost, false) ? engine::audio::DeviceWake::eLost : engine::audio::DeviceWake::ePeriod;
		}

		void wake() noexcept override {
			++wakes;
			_wake.release();
		}

	public:
		Result<std::span<f32>, engine::audio::DeviceError> acquire() noexcept override {
			require(_entered && _started, "acquire while not started");
			if (failingAcquire != 0u && ++_acquires % failingAcquire == 0u) {
				return Unexpected { engine::audio::DeviceError::eFailed };
			}

			_held = _handed.channels > 0u ? _buffer.size() / _handed.channels : 0u;
			return std::span { _buffer };
		}

		Result<void, engine::audio::DeviceError> release(const u32 frames_) noexcept override {
			require(_entered && _started, "release while not started");
			const auto held = std::exchange(_held, None);
			require(held && frames_ <= *held, "release without acquire or of more frames than acquired");
			if (releaseError) {
				return Unexpected { *std::exchange(releaseError, None) };
			}

			const auto released = std::min<std::size_t>(frames_, held.value_or(0u)) * _handed.channels;
			output.insert(output.end(), _buffer.begin(), _buffer.begin() + static_cast<std::ptrdiff_t>(released));
			return {};
		}

		std::chrono::nanoseconds queued() noexcept override {
			require(_entered, "queued outside the thread");
			return latency;
		}

	public:
		[[nodiscard]] auto count(const Call call_) const {
			return std::ranges::count(calls, call_);
		}

	private:
		static void require(const bool allowed_, const std::string_view what_) {
			if (not allowed_) {
				ADD_FAILURE() << "FakeDevice: " << what_;
			}
		}
	};
}
