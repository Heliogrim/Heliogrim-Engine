#pragma once

#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Pill label; `on_` marks it selected so the theme draws the active fill.
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeChip(String label_, const bool on_ = false);
}
