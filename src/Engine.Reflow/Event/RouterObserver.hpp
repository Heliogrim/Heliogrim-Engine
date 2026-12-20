#pragma once

#include "../Widget/__fwd.hpp"
#include "../Window/__fwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	/**
	 * Passive listener of the router: sees the hover path and the input which dismisses transient UI.
	 */
	struct RouterObserver {
		virtual ~RouterObserver() = default;

		/** After every hover diff, path_ is root first. */
		virtual void onHoverPath(ref<const sptr<Window>> window_, ref<const Vector<wptr<Widget>>> path_) = 0;

		/** On mouse down, wheel and key down, before the event is routed. */
		virtual void onDismissInput(ref<const sptr<Window>> window_) = 0;

		virtual void onWindowRemoved(ref<const sptr<Window>> window_) = 0;
	};
}
