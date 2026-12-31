#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * A square button which only shows an icon; "on" is the style state eSelected.
	 */
	[[nodiscard]] sptr<engine::reflow::uikit::ActionButton> makeIconButton(
		const StringView icon_,
		std::function<void()> onClick_
	);
}
