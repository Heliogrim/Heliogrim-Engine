#pragma once

#include "Lifetime.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	enum class Unwritten : u8 {
		eError,
		eClear,
		eKeepLast,
		eSkipReaders
	};

	/** `eKeepLast` needs content surviving the frame, so only persistent or history resources may use it. */
	[[nodiscard]] bool validUnwritten(Unwritten policy_, Lifetime lifetime_) noexcept;
}
