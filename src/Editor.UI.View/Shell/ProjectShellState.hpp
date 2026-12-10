#pragma once

#include "DocumentRecord.hpp"
#include "PanelPlace.hpp"
#include "WindowDock.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	struct ProjectShellState {
		/** [0] = main */
		Vector<WindowDock> windows;
		DenseMap<String, PanelPlace> lastPlacement;
		Vector<DocumentRecord> documents;
	};
}
