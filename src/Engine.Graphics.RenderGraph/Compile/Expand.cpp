#include "Expand.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

Result<ExpandedGraph, Vector<engine::diag::Diagnostic>> hg::engine::render::graph::expand(
	ref<const Shape> shape_,
	ref<const BlockRegistry> registry_,
	ref<const FeatureSet> features_
) {
	ExpandedGraph graph { .slots = shape_.slots() };
	Vector<diag::Diagnostic> diags {};
	Vector<ptr<const EffectBlock>> declared {};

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
				diag::Diagnostic::error(codes::rg("missing-provider"), std::format("no registered block provides feature '{}'", feature.name))
				.note("register a block that provides the feature, or drop it from the enabled set")
			);
			continue;
		}
		if (std::ranges::contains(declared, provider.get())) {
			continue;
		}
		declared.push_back(provider.get());

		const auto known = graph.declaration.requires_.size();
		BlockBuilder builder { graph.declaration };
		provider->declare(builder);
		pending.append_range(std::span { graph.declaration.requires_ }.subspan(known));
	}

	diags.append_range(graph.declaration.diagnostics);
	if (not diags.empty()) {
		return Unexpected<Vector<diag::Diagnostic>> { std::move(diags) };
	}
	graph.live.assign(graph.declaration.passes.size(), true);
	return Expected<ExpandedGraph> { std::move(graph) };
}
