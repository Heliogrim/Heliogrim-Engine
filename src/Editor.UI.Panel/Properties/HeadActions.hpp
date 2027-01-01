#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui {
	/* What the buttons of the panel head do. */
	struct HeadActions {
		std::function<void()> toggleLock;
		/* Gets the button, which the menu opens below and gets the focus back. */
		std::function<void(ref<const sptr<engine::reflow::Widget>>)> openMore;
	};
}
