#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Scheduler;
import std;
#endif

namespace hg::test {
	/**
	 * Waits for a flag another context sets: yields the fiber, or the thread on a plain thread.
	 * The deadline is only a hang guard, never part of what a test asserts.
	 */
	template <typename Pred_>
	bool yieldUntil(Pred_&& pred_, const unsigned ms_ = 20'000u) {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms_);
		while (not pred_()) {
			if (std::chrono::steady_clock::now() > deadline) { return false; }

			if (engine::scheduler::fiber::self::current() != nullptr) {
				engine::scheduler::fiber::self::yield();
			} else {
				std::this_thread::yield();
			}
		}
		return true;
	}
}
