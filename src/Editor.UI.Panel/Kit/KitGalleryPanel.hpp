#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * Debug panel: every uikit primitive in every state; hover, press and focus are forced, disabled goes through setEnabled.
	 * The tooltips of the samples and of the panel head attach to the given service.
	 */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makeKitGalleryPanel(
		ref<const sptr<engine::reflow::uikit::TooltipService>> tooltips_
	);
}
