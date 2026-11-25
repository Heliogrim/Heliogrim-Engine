#pragma once

#include "CompileContext.hpp"
#include "InterfaceSource.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	/** Turns the graph-class interface entries of every pass effect into reads and writes, and checks the stage contract. */
	[[nodiscard]] Vector<diag::Diagnostic> bind(ref<ExpandedGraph> graph_, ref<InterfaceSource> source_);
}
