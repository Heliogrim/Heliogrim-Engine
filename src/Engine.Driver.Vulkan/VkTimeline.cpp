#include "VkTimeline.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Graphics/vkinc.hpp>

import Engine.Logging;
import std;

using namespace hg::driver::vk;
using namespace hg;

namespace {
	[[nodiscard]] VkSemaphore makeTimeline(const ::vk::Device device_) {
		const ::vk::SemaphoreTypeCreateInfo type { ::vk::SemaphoreType::eTimeline, 0uLL };
		return device_.createSemaphore(::vk::SemaphoreCreateInfo { {}, &type });
	}

	/**
	 * @details Blocking acquisition that announces itself, so the completer's post-timeout try-lock round yields
	 *	to it instead of retaking the lock every round.
	 */
	class ContendedLock {
	public:
		ContendedLock(ref<concurrent::SpinMutex> mtx_, ref<std::atomic<u32>> contenders_) :
			_guard((contenders_.fetch_add(1uL), mtx_)) {
			// Announced until the lock is held; the lock-free retry of the completer yields meanwhile.
			contenders_.fetch_sub(1uL);
		}

	private:
		concurrent::SpinLock _guard;
	};
}

VkTimeline::VkTimeline(ref<const ::vk::Device> device_, const u64 retainValues_) :
	_device(device_),
	_timeline(makeTimeline(device_)),
	_wake(nullptr),
	_retain(retainValues_) {
	_reached->set();
	try {
		_wake = makeTimeline(device_);
		_completer = std::thread { [this] { complete(); } };
	} catch (...) {
		if (_wake != nullptr) {
			device_.destroySemaphore(_wake);
		}
		device_.destroySemaphore(_timeline);
		throw;
	}
}

VkTimeline::~VkTimeline() {
	shutdown();

	const ::vk::Device device { _device };
	device.destroySemaphore(_wake);
	device.destroySemaphore(_timeline);
}

VkSemaphore VkTimeline::semaphore() const noexcept {
	return _timeline;
}

u64 VkTimeline::signal() noexcept {
	return _next.fetch_add(1uLL, std::memory_order::relaxed) + 1uLL;
}

sptr<engine::scheduler::Signal> VkTimeline::waitable(const u64 value_) {
	ContendedLock guard { _lock, _contenders };

	if (_stopped) {
		return _reached;
	}

	// Prune reached Signals out of the map; waiters keep theirs alive through their sptr.
	while (not _signals.empty()) {
		const auto first = _signals.begin()->first;
		// Subtraction form: `first + _retain` overflows for a large retention.
		if (first > _completed || value_ < first || value_ - first < _retain) {
			break;
		}
		_signals.erase(_signals.begin());
	}

	// Counter first: a value the GPU already reached must not park behind the completer's wake round trip.
	if (value_ > _completed) {
		try {
			const auto counter = ::vk::Device { _device }.getSemaphoreCounterValue(_timeline);
			for (auto it = _signals.upper_bound(_completed); it != _signals.end() && it->first <= counter; ++it) {
				it->second->set();
			}
			_completed = std::max(_completed, counter);
		} catch (const ::vk::SystemError& error_) {
			// Slow path: the completer owns the failure handling (it reads the counter too).
			IM_CORE_ERRORF("VkTimeline::waitable could not read the counter, falling back to the completer: {}", error_.what());
		}
	}

	if (const auto it = _signals.find(value_); it != _signals.end()) {
		return it->second;
	}

	if (value_ <= _completed) {
		return _reached;
	}

	auto signal = _signals.emplace(value_, make_sptr<engine::scheduler::Signal>()).first->second;
	if (value_ < _waitingFor) {
		wakeLocked();
	}
	return signal;
}

void VkTimeline::shutdown() {
	{
		ContendedLock guard { _lock, _contenders };
		if (not _stopped) {
			_stopped = true;
			wakeLocked();
		}
	}

	// Concurrent callers all block until the one join finished.
	std::call_once(
		_joinOnce,
		[this] {
			if (_completer.joinable()) {
				_completer.join();
			}
		}
	);
}

void VkTimeline::wakeLocked() noexcept {
	++_wakeValue;
	const ::vk::Device device { _device };
	try {
		device.signalSemaphore(::vk::SemaphoreSignalInfo { _wake, _wakeValue });
	} catch (const ::vk::SystemError& error_) {
		// Out of host or device memory, the device is alive: the completer's 1 s wait timeout re-evaluates instead.
		IM_CORE_ERRORF("VkTimeline could not signal its wake semaphore: {}", error_.what());
	}
}

void VkTimeline::releaseAllLocked() noexcept {
	for (auto it = _signals.upper_bound(_completed); it != _signals.end(); ++it) {
		it->second->set();
	}
	_completed = ~0uLL;
	_stopped = true;
}

void VkTimeline::complete() {
	const ::vk::Device device { _device };

	u64 target = ~0uLL;
	u64 wakeTarget = 0uLL;
	bool timedOut = false;

	for (;;) {
		{
			concurrent::SpinLock guard { _lock, concurrent::defer_lock };

			// After a timeout a contended or announced lock skips the round: re-wait on the same targets, the lock holder
			// (waitable, shutdown) already did the work or woke us. Every other round blocks.
			if (timedOut ? (_contenders.load() == 0uL && guard.try_lock()) : (guard.lock(), true)) {
				// Set under the lock: a concurrent waitable() must not prune a Signal before it is set.
				u64 counter;
				try {
					counter = device.getSemaphoreCounterValue(_timeline);
				} catch (const ::vk::SystemError& error_) {
					IM_CORE_ERRORF("VkTimeline completer stops, vkGetSemaphoreCounterValue failed: {}", error_.what());
					releaseAllLocked();
					return;
				}
				for (auto it = _signals.upper_bound(_completed); it != _signals.end() && it->first <= counter; ++it) {
					it->second->set();
				}
				_completed = std::max(_completed, counter);

				if (_stopped) {
					releaseAllLocked();
					return;
				}

				const auto pending = _signals.upper_bound(_completed);
				target = pending != _signals.end() ? pending->first : ~0uLL;
				_waitingFor = target;
				wakeTarget = _wakeValue + 1uLL;
			}
		}

		const auto semaphores = std::array { _wake, _timeline };
		const auto values = std::array { wakeTarget, target };
		const ::vk::SemaphoreWaitInfo info {
			::vk::SemaphoreWaitFlagBits::eAny,
			// Without a pending value only `wake` is waited on.
			target != ~0uLL ? 2uL : 1uL,
			reinterpret_cast<const ::vk::Semaphore*>(semaphores.data()),
			values.data()
		};

		bool failed = false;
		timedOut = false;
		try {
			// Bounded so a failed wake signal (see wakeLocked) only delays the completer; VK_TIMEOUT loops.
			const auto result = device.waitSemaphores(info, 1'000'000'000uLL);
			timedOut = result == ::vk::Result::eTimeout;
			failed = result != ::vk::Result::eSuccess && not timedOut;
		} catch (const ::vk::SystemError& error_) {
			IM_CORE_ERRORF("VkTimeline completer stops, vkWaitSemaphores failed: {}", error_.what());
			failed = true;
		}

		if (failed) {
			concurrent::SpinLock guard { _lock };
			releaseAllLocked();
			return;
		}
	}
}

u64 VkTimeline::waitingFor() const noexcept {
	ContendedLock guard { _lock, _contenders };
	return _waitingFor;
}
