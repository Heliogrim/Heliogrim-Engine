#pragma once

#include "ChangeNumber.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	/** Starts at 1, so that everything is new to a reader that has seen 0. */
	class ChangeClock {
	private:
		std::atomic<u64> _now = 1uLL;

	public:
		[[nodiscard]] ChangeNumber now() const noexcept;

		/** Sync points only: no writer runs. @returns the number just closed */
		ChangeNumber advance() noexcept;

	public:
		/** Test-only. */
		void debugStartAt(const ChangeNumber number_) noexcept;
	};
}
