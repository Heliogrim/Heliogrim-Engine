#pragma once

#include "EffectBlock.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Owns the known blocks; every feature has at most one provider.
	 */
	class BlockRegistry {
	public:
		using this_type = BlockRegistry;

	public:
		BlockRegistry();

		~BlockRegistry();

	private:
		Vector<uptr<EffectBlock>> _blocks;
		std::unordered_map<FeatureId, nmpt<const EffectBlock>> _providers;

	public:
		/** Runs the block's `declare` once to learn its features; a feature already provided rejects the block. */
		[[nodiscard]] Result<void, diag::Diagnostic> add(uptr<EffectBlock> block_);

		[[nodiscard]] nmpt<const EffectBlock> provider(FeatureId feature_) const;
	};
}
