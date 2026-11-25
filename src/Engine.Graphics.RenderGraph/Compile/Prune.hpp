#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** Clears `live` of every pass whose writes reach no slot sink, imported target or export. */
	void prune(ref<ExpandedGraph> graph_);
}
