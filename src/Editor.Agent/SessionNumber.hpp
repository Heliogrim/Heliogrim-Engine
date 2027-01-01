#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** Names a session in the log. Only SessionTable makes numbers. */
	enum class SessionNumber : u64 {};
}
