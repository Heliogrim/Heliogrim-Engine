#include "Expand.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	u32 rankOf(ref<const Vector<SlotId>> slots_, ref<const Declaration> probe_);
}

Result<ExpandedGraph, Vector<engine::diag::Diagnostic>> hg::engine::render::graph::expand(
	ref<const Shape> shape_,
	ref<const BlockRegistry> registry_,
	ref<const FeatureSet> features_,
	const bool presentTarget_
) {
	auto graph = ExpandedGraph { .slots = shape_.slots() };
	graph.declaration.presentTarget = presentTarget_;
	auto diags = Vector<diag::Diagnostic> {};
	auto declared = Vector<ptr<const EffectBlock>> {};

	FeatureSet pending = features_;
	for (size_t idx = 0uz; idx < pending.size(); ++idx) {
		const auto feature = pending[idx];
		if (std::ranges::contains(graph.features, feature)) {
			continue;
		}

		graph.features.push_back(feature);

		const auto provider = registry_.provider(feature);
		if (provider.get() == nullptr) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("missing-provider"),
					std::format("no registered block provides feature '{}'", feature.name)
				)
				.note("register a block that provides the feature, or drop it from the enabled set")
			);
			continue;
		}

		if (std::ranges::contains(declared, provider.get())) {
			continue;
		}

		declared.push_back(provider.get());

		pending.append_range(registry_.probe(*provider).requires_);
	}

	std::ranges::sort(graph.features, {}, &FeatureId::name);

	// Blocks declare in shape order, so cross-block versions of one resource follow it; registration order breaks ties.
	auto ordered = Vector<std::pair<u32, ptr<const EffectBlock>>> {};
	for (const auto& block : registry_.blocks()) {
		if (std::ranges::contains(declared, block.get())) {
			// a fresh probe, not the registration one: a block's passes may depend on inputs filled after registration (a sky arriving)
			auto probe = Declaration {};
			auto scratch = BlockBuilder { probe };
			block->declare(scratch);
			ordered.emplace_back(rankOf(graph.slots, probe), block.get());
		}
	}

	std::ranges::stable_sort(ordered, {}, &std::pair<u32, ptr<const EffectBlock>>::first);

	for (const auto& [rank, block] : ordered) {
		auto builder = BlockBuilder { graph.declaration };
		block->declare(builder);
	}

	diags.append_range(graph.declaration.diagnostics);
	if (not diags.empty()) {
		return Unexpected<Vector<diag::Diagnostic>> { std::move(diags) };
	}

	graph.live.assign(graph.declaration.passes.size(), true);
	return Expected<ExpandedGraph> { std::move(graph) };
}

/**/

namespace {
	/** `slotIndex * 3 + (before 0, in 1, after 2)`: the earliest pass placement; an unplaced block ranks by its `contributes` slot as `before`. */
	u32 rankOf(ref<const Vector<SlotId>> slots_, ref<const Declaration> probe_) {
		const auto slotAt = [&](const SlotId slot_) { return static_cast<u32>(std::ranges::find(slots_, slot_) - slots_.begin()); };

		auto rank = static_cast<u32>(slots_.size()) * 3u;
		auto placed = false;
		for (const auto& pass : probe_.passes) {
			for (const auto& placement : pass.placements) {
				const auto within = placement.placement == Placement::eBefore ? 0u : (placement.placement == Placement::eIn ? 1u : 2u);
				rank = placed ? std::min(rank, slotAt(placement.slot) * 3u + within) : slotAt(placement.slot) * 3u + within;
				placed = true;
			}
		}

		if (not placed) {
			for (const auto& contribution : probe_.contributions) {
				rank = std::min(rank, slotAt(contribution.slot) * 3u);
			}
		}

		return rank;
	}
}
