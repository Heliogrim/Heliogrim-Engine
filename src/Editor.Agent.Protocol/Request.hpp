#pragma once

#include "ConnectParams.hpp"
#include "RunParams.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	struct Request {
		u64 id = 0;
		std::variant<ConnectParams, RunParams> params;
	};
}
