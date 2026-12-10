#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/** Per project */
	struct WindowDock {
		String id;
		engine::reflow::uikit::DockTree dock;
	};
}
