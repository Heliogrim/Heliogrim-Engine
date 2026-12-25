#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::concurrent {
	class FiberSharedMutex;
	class FiberMutex;
}

namespace hg {
	template <>
	struct mutex_lock<::hg::concurrent::FiberMutex> {
		using type = ::hg::concurrent::UniqueLock<::hg::concurrent::FiberMutex>;
	};

	template <>
	struct mutex_lock<::hg::concurrent::FiberSharedMutex> {
		using type = ::hg::concurrent::UniqueLock<::hg::concurrent::FiberSharedMutex>;
	};
}
