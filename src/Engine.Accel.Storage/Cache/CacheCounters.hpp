#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel {
	struct CacheCounters {
		u64 driverCreates = 0uLL;
		u64 driverCreateMicrosMax = 0uLL;
		u64 driverCreateMicrosP50 = 0uLL;
		u64 driverCreateMicrosP95 = 0uLL;
		/** In-memory hits on an existing key; counts prewarm pre-key/key hits only. */
		u64 hitsT0 = 0uLL;
		u64 hitsT1a = 0uLL;
		/** Successful creates that composed the shaders instead of reusing a stored artifact. */
		u64 fullCompiles = 0uLL;
		u64 hitsT1bDriver = 0uLL;
		u64 misses = 0uLL;
		u64 failures = 0uLL;
		u64 timeToVariantMicrosMax = 0uLL;
		u64 timeToVariantMicrosSum = 0uLL;
	};
}
