#pragma once

#include "TooltipContent.hpp"
#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Tooltip bubble: text and an optional key cap; the theme owns fill, border, padding and text.
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeTooltip(ref<const TooltipContent> content_);
}
