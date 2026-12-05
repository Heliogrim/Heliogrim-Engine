#pragma once

#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::resource {
	/**
	 * Upper bound of content serials; not reachable from data.
	 */
	constexpr u64 contentSerialLimit = 1uLL << 62;

	/**
	 * Draw the next content serial from one global counter (first value 1).
	 */
	[[nodiscard]] u64 nextContentSerial() noexcept;
}
