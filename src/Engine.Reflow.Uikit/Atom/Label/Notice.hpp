#pragma once

#include "Tone.hpp"
#include "../../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Tinted inline message: optional icon, then wrapping text that grows the notice in height.
	 */
	[[nodiscard]] extern SharedPtr<Stack> makeNotice(String text_, const Tone tone_, SharedPtr<Widget> icon_ = nullptr);
}
