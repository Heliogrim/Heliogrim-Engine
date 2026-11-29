#pragma once

#include "CompileContext.hpp"
#include "../Declare/BlockRegistry.hpp"
#include "../Declare/Shape.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::engine::render::graph {
	/** Declares the provider of every enabled feature and, transitively, of what those blocks require. */
	[[nodiscard]] Result<ExpandedGraph, Vector<diag::Diagnostic>> expand(
		ref<const Shape> shape_,
		ref<const BlockRegistry> registry_,
		ref<const FeatureSet> features_,
		const bool presentTarget_ = false
	);
}
