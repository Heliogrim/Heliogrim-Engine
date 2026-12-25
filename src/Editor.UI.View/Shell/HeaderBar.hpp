#pragma once

#include "PanelRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	class EditorShell;

	/**
	 * Top bar of the main window: the menu labels, the inert Ctrl K field and the window buttons.
	 * The active controls are the View label, which opens the panel list and the layout reset, and the three window buttons.
	 */
	class HeaderBar final :
		public InheritMeta<HeaderBar, engine::reflow::uikit::Stack> {
	public:
		using this_type = HeaderBar;

	public:
		HeaderBar(
			ref<engine::reflow::EventRouter> router_,
			wptr<engine::reflow::Window> window_,
			ref<EditorShell> shell_,
			ref<PanelRegistry> registry_
		);

		~HeaderBar() override;

	private:
		ref<engine::reflow::EventRouter> _router;
		wptr<engine::reflow::Window> _window;
		ref<EditorShell> _shell;
		ref<PanelRegistry> _registry;

		Opt<engine::reflow::PopupHandle> _menu = None;

		sptr<engine::reflow::Widget> _menuButton;

	public:
		/** Closes every popup the bar opened; unmount calls it before the window content goes. */
		void closePopups();

	private:
		void build();

		void openMenu();

	public:
		[[nodiscard]] static sptr<HeaderBar> make(
			ref<engine::reflow::EventRouter> router_,
			wptr<engine::reflow::Window> window_,
			ref<EditorShell> shell_,
			ref<PanelRegistry> registry_
		);
	};
}
