#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * One `FixedState` per entry of `ordered_`, in the same order.
	 * Colour formats follow the colour writes in declaration order; the layer, sample and blend checks fail the compile.
	 */
	[[nodiscard]] Result<Vector<accel::FixedState>, Vector<diag::Diagnostic>> derivePassStates(
		ref<const Vector<PassHandle>> ordered_,
		ref<const ExpandedGraph> graph_
	);
}
