#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	/* T_ unless it is void, else what fn_ returns, unwrapped from Opt. */
	template <class T_, class Result_>
	struct PollValue :
		std::type_identity<T_> {};

	template <class Result_>
	struct PollValue<void, Result_> :
		std::type_identity<Result_> {};

	template <class Result_> requires IsOpt<Result_>
	struct PollValue<void, Result_> :
		std::type_identity<std::remove_cvref_t<typename Result_::value_type>> {};

	template <class T_, class Fn_>
	using PollValueType = typename PollValue<T_, std::remove_cvref_t<std::invoke_result_t<ref<std::decay_t<Fn_>>>>>::type;
}
