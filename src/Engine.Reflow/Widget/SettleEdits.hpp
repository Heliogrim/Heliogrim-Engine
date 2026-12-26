#pragma once

#include "Widget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	/** Settles every widget below root_, root_ included, also in collapsed or hidden parts. */
	extern void settleEdits(ref<const sptr<Widget>> root_);
}
