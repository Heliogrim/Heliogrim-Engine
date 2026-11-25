#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	/** reach[a][b]: b depends on a over ordering edges; sibling diverge writers only through a version one reads. */
	[[nodiscard]] Vector<Vector<bool>> reachability(ref<const ExpandedGraph> graph_);

	/**
	 * RG0005 inside diverge zones: shared reads of an overlapping view need one layout, and a write conflicts with any other access to
	 * an overlapping view in another branch unless one pass depends on the other. A reader of version n beside the writer of n+1 is
	 * ordered by the implicit read-to-write edge; the write-to-write edge between sibling branches orders nothing.
	 */
	[[nodiscard]] Vector<diag::Diagnostic> checkZones(ref<const ExpandedGraph> graph_);
}
