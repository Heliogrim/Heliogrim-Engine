#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Live passes in topological order of `edges()`; ties go to the shape slot order
	 * (`before` ahead of `in` ahead of `after`), then to declaration order.
	 */
	/** Per pass, its earliest slot anchor as `slotIndex * 3 + (before 0, in 1, after 2)`; unanchored passes rank last. */
	[[nodiscard]] Vector<u32> slotRanks(ref<const ExpandedGraph> graph_);

	[[nodiscard]] Vector<PassHandle> order(ref<const ExpandedGraph> graph_);
}
