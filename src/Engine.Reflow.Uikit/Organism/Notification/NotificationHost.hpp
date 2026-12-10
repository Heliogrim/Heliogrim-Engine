#pragma once

#include "NotificationCenter.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Card column on the notification layer, kept at the bottom right of the window by a ticker.
	 * The host is only as large as its cards, so the layer never covers more than the toasts.
	 */
	class NotificationHost final :
		public VerticalLayout {
	public:
		using this_type = NotificationHost;

	private:
		NotificationHost();

	public:
		~NotificationHost() override;

	public:
		/**
		 * Orderly teardown: closes the history popup, removes the ticker and drops the layer. Idempotent.
		 * Without it everything stays inert regardless of destruction order: the destructor touches nothing,
		 * the ticker holds the host weakly, and every path into the centre checks its alive token.
		 */
		void unmount();

	private:
		ptr<EventRouter> _router = nullptr;
		ptr<NotificationCenter> _center = nullptr;
		ptr<UiQueue> _queue = nullptr;
		wptr<bool> _alive;
		wptr<Window> _window;
		wptr<Host> _host;
		u64 _ticker = 0uLL;
		u64 _subscription = 0uLL;
		Opt<PopupHandle> _history;
		bool _dirty = true;

	public:
		[[nodiscard]] static sptr<NotificationHost> mount(
			ref<EventRouter> router_,
			ref<const sptr<Window>> window_,
			ref<NotificationCenter> center_,
			ref<UiQueue> queue_
		);

	private:
		void onTick();

		void rebuild();

		void place();

		void openHistory();
	};
}
