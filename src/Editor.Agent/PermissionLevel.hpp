#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** Ordered: a session may run commands up to its level. */
	enum class PermissionLevel : u8 {
		eRead,
		ePropose,
		eDirectEdit,
		eBuildAndTest,
		eOutward
	};
}
