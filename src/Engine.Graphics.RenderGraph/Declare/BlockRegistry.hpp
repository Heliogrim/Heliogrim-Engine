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
		DenseMap<FeatureId, nmpt<const EffectBlock>, std::hash<FeatureId>> _providers;
		/* what `add` learned from the throwaway declare: requires, placements, contributions */
		DenseMap<ptr<const EffectBlock>, Declaration> _probes;

	public:
		/** Runs the block's `declare` once to learn its features; a feature already provided rejects the block. */
		[[nodiscard]] Result<void, diag::Diagnostic> add(uptr<EffectBlock> block_);

		[[nodiscard]] nmpt<const EffectBlock> provider(const FeatureId feature_) const;

		/** Blocks in registration order. */
		[[nodiscard]] std::span<const uptr<EffectBlock>> blocks() const noexcept;

		[[nodiscard]] ref<const Declaration> probe(ref<const EffectBlock> block_) const;
	};
}
