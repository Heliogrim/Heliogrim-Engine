#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::graphics {
	/** Capacities in records. */
	struct TableShape {
		StringView name;
		u64 stride;
		u64 initial = 1uLL;
		u64 maximum = std::numeric_limits<u64>::max();
		u64 step = 1uLL;
		f32 factor = 1.5F;
	};
}
