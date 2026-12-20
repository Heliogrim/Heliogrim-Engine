#pragma once

#include "Tone.hpp"
#include "../../Desc/Surface.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Round status marker; size and colour come from the theme.
	 */
	[[nodiscard]] extern SharedPtr<Surface> makeDot(const Tone tone_);
}
