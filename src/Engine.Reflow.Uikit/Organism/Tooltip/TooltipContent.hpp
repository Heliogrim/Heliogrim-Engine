#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	struct TooltipContent {
		String text;
		// Key hint shown as a key cap, empty for none.
		String kbd;
	};
}
