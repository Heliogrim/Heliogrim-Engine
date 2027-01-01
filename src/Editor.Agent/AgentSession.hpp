#pragma once

#include "PermissionLevel.hpp"
#include "SessionNumber.hpp"
#include "SessionToken.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	struct AgentSession {
		SessionToken token;
		SessionNumber number;
		String clientName;
		PermissionLevel granted;
		std::chrono::system_clock::time_point started;
	};
}
