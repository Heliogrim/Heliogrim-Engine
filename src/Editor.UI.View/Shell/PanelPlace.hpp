#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	struct PanelPlace {
		String window;
		u64 stack = 0uLL;
	};
}
