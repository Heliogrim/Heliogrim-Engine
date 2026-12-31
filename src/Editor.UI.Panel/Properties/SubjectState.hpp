#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	enum class SubjectState : u8 {
		/* The shown subject exists, or there is none. */
		eAlive,
		eComponentGone,
		eActorGone
	};
}
