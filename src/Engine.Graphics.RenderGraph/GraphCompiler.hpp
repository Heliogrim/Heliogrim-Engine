#pragma once

#include "Compile/InterfaceSource.hpp"
#include "CompiledGraph.hpp"
#include "Declare/BlockRegistry.hpp"
#include "Declare/Shape.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::engine::render::graph {
	/** Placeholder until W13 or the engine grows a settings type: the caller folds the graph-relevant settings into one hash. */
	struct Settings {
		u64 hash;
		/** The target rests in `ePresentSrcKHR`; read by declare, so the caller folds it into `hash` as well. */
		bool presentTarget = false;
	};

	/** The key has no registry component: the BlockRegistry must be frozen before the first compile. */
	[[nodiscard]] GraphKey keyOf(ref<const Shape> shape_, ref<const FeatureSet> features_, ref<const Settings> settings_);

	class GraphCompiler {
	public:
		using this_type = GraphCompiler;

	public:
		/**
		 * Expand, bind, validate (with zones), prune, order, optimise, lifetimes, barriers, switch ranges. Stops at the first step
		 * that reports an error, so ordering and barriers only ever see a valid graph; a diagnosed graph is never compiled.
		 */
		[[nodiscard]] Result<Arci<const CompiledGraph>, Vector<diag::Diagnostic>> compile(
			ref<const Shape> shape_,
			ref<const BlockRegistry> registry_,
			ref<const FeatureSet> features_,
			ref<const Settings> settings_,
			ref<InterfaceSource> source_
		) const;
	};
}
