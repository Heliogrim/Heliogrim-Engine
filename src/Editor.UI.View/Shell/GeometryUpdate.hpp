#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	/** One window geometry event as the shell keeps it between ticks. */
	struct GeometryUpdate {
		math::ivec2 offset;
		math::ivec2 size;
		bool maximized;
	};
}
