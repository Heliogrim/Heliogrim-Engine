#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::test {
	/**
	 * For state without a notifier; bounded so a regression fails instead of hanging.
	 */
	template <typename Fn_>
	bool spinUntil(Fn_&& pred_, const std::chrono::seconds timeout_ = std::chrono::seconds { 5 }) {
		const auto deadline = std::chrono::steady_clock::now() + timeout_;
		while (not pred_()) {
			if (std::chrono::steady_clock::now() > deadline) { return false; }
			std::this_thread::yield();
		}
		return true;
	}
}
