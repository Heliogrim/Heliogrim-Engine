#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler {
	/**
	 * The group of workers sharing a cache that Frame work prefers; eInherit is a request to resolve the group.
	 */
	enum class CacheGroup : u8 {
		eFirst,
		eSecond,
		eInherit
	};

	/**
	 * Resolves eInherit to the group of the running task, eFirst if there is none; never returns eInherit.
	 */
	[[nodiscard]] CacheGroup resolveCacheGroup(const CacheGroup requested_) noexcept;
}
