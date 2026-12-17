#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std23.function_ref;
#endif

namespace hg {
	template <typename Fn_, typename... Args_>
	using FnRef = std23::function_ref<Fn_, Args_...>;

}
