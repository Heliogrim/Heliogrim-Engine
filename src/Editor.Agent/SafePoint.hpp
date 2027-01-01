#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** Runs the closure at the safe point of the engine and returns after it ran. */
	using SafePoint = std::function<void(ref<const std::function<void()>>)>;
}
