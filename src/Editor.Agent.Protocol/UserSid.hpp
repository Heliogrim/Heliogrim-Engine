#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** The SID of the user of this process as `S-1-...`; empty if it cannot be read. */
	[[nodiscard]] extern Opt<String> currentUserSid();
}
