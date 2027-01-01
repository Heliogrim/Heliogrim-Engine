#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::editor::ui {
	/* What the buttons of the panel head do. */
	struct HeadActions {
		std::function<void()> toggleLock;
	};
}
