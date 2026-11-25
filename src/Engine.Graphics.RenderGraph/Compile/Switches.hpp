#pragma once

#include "Barriers.hpp"
#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** What a branch that does not write a joined resource does instead, when nothing before the switch wrote it. */
	struct UnwrittenAction {
		ResourceHandle resource {};
		/** The subresources the branch leaves unwritten. */
		ResourceView view {};
		/** `eClear` clears it before the join, `eSkipReaders` disables `readers`. */
		Unwritten policy {};
		/** The passes after the switch reading the joined version. */
		Vector<PassHandle> readers;
	};

	/**
	 * One switch over an ordered pass list. Every branch, empty or untouched ones too, exits with each joined resource in its join
	 * state: the layout and access of the first use after the switch (the strictest first use over the branches of a later switch, a write
	 * beating a read, ties to the lowest branch), else its resting state.
	 */
	struct SwitchRange {
		u32 switchIndex {};
		/** Index into the result vector of the enclosing switch's range; None for a top-level switch. */
		Opt<u32> parentTable;
		/** The branch of the enclosing switch that holds this one; None for a top-level switch. */
		Opt<u32> parentBranch;
		/** Positions in the ordered list, one range per branch; an empty branch has count 0. */
		Vector<Range> branchPasses;
		Vector<BarrierSet> branchExit;
		Vector<Vector<UnwrittenAction>> unwritten;
	};

	/**
	 * One entry per switch (diverges excluded), outer switches before the switches nested in them. Every subresource a branch
	 * touches is joined per view; subresources no branch touches keep their state through the switch.
	 */
	[[nodiscard]] Vector<SwitchRange> buildSwitchRanges(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_);

	/**
	 * Barriers over `ordered_` where each switch branch starts from the switch-entry state and ends in the join state, and the
	 * passes after a switch continue from the join state. Defined beside the switch builder.
	 */
	[[nodiscard]] RangeBarriers deriveSwitched(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_);
}
