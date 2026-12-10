#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/** The document's place is where its panel sits in a dock tree. */
	struct DocumentRecord {
		engine::reflow::uikit::PanelId panel;
		/** Opaque, written by the kind's saveState */
		String state;
	};
}
