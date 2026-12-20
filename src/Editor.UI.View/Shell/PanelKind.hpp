#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	struct PanelKind {
		String id;
		String title;

		/** Icon id of the tab; empty: panel.unknown. */
		String icon;

		bool rendersScene = false;
		bool tool = false;

		/** Builds the panel content; nullptr: the tab is dropped. */
		std::function<sptr<engine::reflow::Widget>(ref<const engine::reflow::uikit::PanelId>, const StringView state_)> make;

		/** Serializes the live panel; empty: stateless. */
		std::function<String(ref<const engine::reflow::Widget>)> saveState;
	};
}
