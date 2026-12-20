#pragma once

#include "Tone.hpp"
#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Tinted status label; the text is upper-cased (ASCII only).
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeBadge(String label_, const Tone tone_);
}
