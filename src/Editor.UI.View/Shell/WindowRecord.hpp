#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	/** Per user (machine): window geometry only. */
	struct WindowRecord {
		String id;

		math::ivec2 offset;
		math::ivec2 size;

		String monitor;
		math::ivec2 monitorOffset;
		math::ivec2 monitorSize;
		float monitorScale = 1.F;

		bool maximized = false;
	};
}
