#pragma once

#include "DialogHandle.hpp"
#include "DialogSpec.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Shows the dialog on the window, modal ones through the router. The result fires exactly once with the pressed button,
	 * or the cancel button when the dialog is closed otherwise. Enter runs the focused button (the default one when focus is elsewhere), Escape the cancel button.
	 */
	[[nodiscard]] DialogHandle showDialog(
		ref<EventRouter> router_,
		ref<const sptr<Window>> window_,
		mref<DialogSpec> spec_,
		std::function<void(const u32 button_)> onResult_
	);

	void closeDialog(ref<EventRouter> router_, ref<const DialogHandle> handle_);

	/** One title, one text, a cancel button and a confirm button (default). */
	[[nodiscard]] DialogSpec confirmDialog(const StringView title_, const StringView text_, const StringView confirm_, const bool destructive_);
}
