#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** Asks the author whether the named client may connect and answers through done_, from any thread. Must not block. */
	using ApprovalFunction = std::function<void(String clientName_, std::function<void(bool allowed_)> done_)>;
}
