#pragma once

#include "SpinLock.hpp"
#include "../Forward.hpp"
#include "../Meta/Reference.hpp"

namespace hg {
	template <typename Mutex_>
	struct mutex_lock {};

	template <>
	struct mutex_lock<::hg::concurrent::SpinMutex> {
		using type = ::hg::concurrent::SpinLock;
	};

	template <typename Mutex_>
	using mutex_lock_t = mutex_lock<Mutex_>::type;

	/**/

	template <typename Mutex_, typename Lock_ = mutex_lock_t<::hg::meta::drop_ref_t<Mutex_>>, typename Fn_>
	decltype(auto) withLock(Mutex_&& mtx_, Fn_&& fn_) {
		auto guard = Lock_ { ::hg::forward<Mutex_>(mtx_) };
		return ::hg::forward<Fn_>(fn_)();
	}

	template <typename Mutex_, typename Lock_ = mutex_lock_t<::hg::meta::drop_ref_t<Mutex_>>, typename... Args_, typename Fn_>
		requires (sizeof...(Args_) > 0)
	decltype(auto) withLock(Mutex_&& mtx_, Args_&&... args_, Fn_&& fn_) {
		auto guard = Lock_ { ::hg::forward<Mutex_>(mtx_), ::hg::forward<Args_>(args_)... };
		return hg::forward<Fn_>(fn_)();
	}
}
