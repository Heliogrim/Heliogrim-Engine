#pragma once

#include "ShellLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	struct PanelKind {
		String id;
		String title;
		bool rendersScene = false;
		bool tool = false;

		/** Builds the panel content; nullptr: the tab is dropped. */
		std::function<sptr<engine::reflow::Widget>(ref<const engine::reflow::uikit::PanelId>, const StringView state_)> make;

		/** Serializes the live panel; empty: stateless. */
		std::function<String(ref<const engine::reflow::Widget>)> saveState;
	};

	class PanelRegistry {
	public:
		void add(mref<PanelKind> kind_);

		[[nodiscard]] Opt<ref<const PanelKind>> find(const StringView id_) const;

		[[nodiscard]] Vector<nmpt<const PanelKind>> toolPanels() const;

	private:
		Vector<uptr<PanelKind>> _kinds;
	};
}
