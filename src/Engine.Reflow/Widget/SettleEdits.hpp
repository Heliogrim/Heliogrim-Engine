#pragma once

#include "Widget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow {
	/** Settles every widget below root_, root_ included, also in collapsed or hidden parts. */
	extern void settleEdits(ref<const sptr<Widget>> root_);

	[[nodiscard]] extern bool isFocusInside(ref<const Widget> subtree_);

	/** Focuses target_ if the focus of its window is inside subtree_. */
	extern void moveFocusOut(ref<const sptr<Widget>> subtree_, ref<const sptr<Widget>> target_);

	/** For a subtree about to leave: to its nearest focusable parent, without one the focus is cleared. */
	extern void moveFocusOut(ref<const sptr<Widget>> subtree_);
}
