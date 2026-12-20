#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	/**
	 * Bottom bar of the main window: the running progress and the unread count on the right.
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
			ref<engine::reflow::uikit::NotificationCenter> center_
		);

		~StatusFooter() override;

	private:
		ref<engine::reflow::EventRouter> _router;
		wptr<engine::reflow::Window> _window;
		ptr<engine::reflow::uikit::NotificationCenter> _center;
		/** The centre may die before the footer; every touch of it checks this first. */
		wptr<bool> _alive;
		u64 _subscription = 0uLL;

		Opt<engine::reflow::PopupHandle> _history = None;

		sptr<engine::reflow::uikit::Text> _progress;
		sptr<engine::reflow::uikit::Text> _unread;

	public:
		/** Closes every popup the footer opened; unmount calls it before the window content goes. */
		void closePopups();

		/** Rereads the running progress and the unread count from the centre. */
		void refresh();

	private:
		void build();

		void openHistory();

	public:
		/** Builds the footer and subscribes it to the centre's change hook; the destructor unsubscribes. */
		[[nodiscard]] static sptr<StatusFooter> make(
			ref<engine::reflow::EventRouter> router_,
			wptr<engine::reflow::Window> window_,
			ref<engine::reflow::uikit::NotificationCenter> center_
		);
	};
}
