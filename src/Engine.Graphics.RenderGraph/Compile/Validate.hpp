#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::engine::render::graph {
	[[nodiscard]] Vector<diag::Diagnostic> validate(ref<const ExpandedGraph> graph_);
}
