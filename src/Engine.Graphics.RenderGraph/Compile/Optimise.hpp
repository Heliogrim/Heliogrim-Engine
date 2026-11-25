#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** Times consecutive uses of one resource along the order need different image layouts. */
	[[nodiscard]] u32 layoutChanges(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_);

	/** Weighted layout changes plus attachment switches between consecutive graphics passes. */
	[[nodiscard]] u32 cost(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_);

	/**
	 * The reorder rule: greedily picks, among passes whose dependencies are placed, the one with the lowest cost
	 * (layout changes, attachment switches); exact ties go by slot rank, then declaration order.
	 * Never moves a pass across an edge and never returns an order costing more than its input.
	 */
	void optimise(ref<Vector<PassHandle>> order_, ref<const ExpandedGraph> graph_);
}
