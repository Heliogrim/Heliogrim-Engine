#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	struct RestoredPlacement {
		math::ivec2 offset;
		math::ivec2 size;
		bool maximized;
		/** False for a never-measured, non-maximised record: the window keeps whatever it has. */
		bool apply = true;
	};
}
