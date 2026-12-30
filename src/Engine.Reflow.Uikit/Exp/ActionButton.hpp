#pragma once

#include "Button.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Button which swallows the press and fires on the release of the left mouse button, if it was pressed itself.
	 */
	class ActionButton :
		public InheritMeta<ActionButton, Button> {
	public:
		using this_type = ActionButton;

	public:
		std::function<void()> onClick;

		/** Off for a button which neither a click nor Tab focuses, like the buttons of a window title bar. */
		bool takesFocus = true;

	public:
		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;

		/** Enter and Space on the focused button run the click hook. */
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		[[nodiscard]] bool isFocusable() const noexcept override;
	};
}
