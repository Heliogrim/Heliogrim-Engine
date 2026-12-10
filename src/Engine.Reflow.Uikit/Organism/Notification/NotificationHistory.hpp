#pragma once

#include "NotificationCenter.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Tile list of the notification history, newest first, each entry with its actions. Marks the centre read.
	 */
	[[nodiscard]] sptr<Widget> makeNotificationHistory(ref<EventRouter> router_, ref<NotificationCenter> center_);
}
