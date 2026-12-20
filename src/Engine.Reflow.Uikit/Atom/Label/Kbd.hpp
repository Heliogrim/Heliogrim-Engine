#pragma once

#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Key cap label; the theme owns its fill, padding and text.
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeKbd(String label_);
}
