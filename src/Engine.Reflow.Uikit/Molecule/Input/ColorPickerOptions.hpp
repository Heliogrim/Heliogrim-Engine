#pragma once

#include "RecentColors.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	class TooltipService;

	struct ColorPickerOptions {
		// Without it all swatches are empty
		sptr<RecentColors> recent {};
		// A function, as each opening builds a new picker; without it the eyedropper has no glyph.
		// It gets the button, whose state the glyph follows.
		std::function<sptr<Widget>(ref<const Widget>)> eyedropperIcon {};
		wptr<TooltipService> tooltips {};
	};
}
