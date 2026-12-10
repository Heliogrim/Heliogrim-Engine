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
	 * Bottom bar of the main window: the view menu on the left, the running progress and the unread count on the right.
	 * The unread button opens the notification history above the footer.
	 */
	class StatusFooter final :
		public engine::reflow::uikit::Stack {
	public:
		using this_type = StatusFooter;

	public:
		StatusFooter(
			ref<engine::reflow::EventRouter> router_,
			wptr<engine::reflow::Window> window_,
			ref<engine::reflow::uikit::NotificationCenter> center_,
			ref<EditorShell> shell_,
			ref<PanelRegistry> registry_
		);

		~StatusFooter() override;

	private:
		ref<engine::reflow::EventRouter> _router;
		wptr<engine::reflow::Window> _window;
		ptr<engine::reflow::uikit::NotificationCenter> _center;
		/** The centre may die before the footer; every touch of it checks this first. */
		wptr<bool> _alive;
		u64 _subscription = 0uLL;
		ref<EditorShell> _shell;
		ref<PanelRegistry> _registry;

		Opt<engine::reflow::PopupHandle> _history = None;
		Opt<engine::reflow::PopupHandle> _menu = None;

		sptr<engine::reflow::uikit::Text> _progress;
		sptr<engine::reflow::uikit::Text> _unread;
		sptr<engine::reflow::Widget> _menuButton;

	public:
		/** Closes every popup the footer opened; unmount calls it before the window content goes. */
		void closePopups();

		/** Rereads the running progress and the unread count from the centre. */
		void refresh();

	private:
		void build();

		void openHistory();

		void openMenu();

	public:
		/** Builds the footer and subscribes it to the centre's change hook; the destructor unsubscribes. */
		[[nodiscard]] static sptr<StatusFooter> make(
			ref<engine::reflow::EventRouter> router_,
			wptr<engine::reflow::Window> window_,
			ref<engine::reflow::uikit::NotificationCenter> center_,
			ref<EditorShell> shell_,
			ref<PanelRegistry> registry_
		);
	};
}
