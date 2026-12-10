#pragma once

#include "PanelKind.hpp"
#include "ShellLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	class PanelRegistry {
	public:
		void add(mref<PanelKind> kind_);

		[[nodiscard]] Opt<ref<const PanelKind>> find(const StringView id_) const;

		[[nodiscard]] Vector<nmpt<const PanelKind>> toolPanels() const;

		/** A panel that renders the scene is bound to the main window's render target. */
		[[nodiscard]] bool canTearOut(const StringView id_) const;

	private:
		Vector<uptr<PanelKind>> _kinds;
	};
}
