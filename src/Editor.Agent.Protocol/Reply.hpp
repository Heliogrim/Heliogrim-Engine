#pragma once

#include "ConnectResult.hpp"
#include "ErrorResult.hpp"
#include "RunResult.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	struct Reply {
		/** Empty if the request was too broken to carry an id. */
		Opt<u64> id;
		std::variant<ConnectResult, RunResult, ErrorResult> body;
	};
}
