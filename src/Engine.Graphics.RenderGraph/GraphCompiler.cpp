#include "GraphCompiler.hpp"

#include "Compile/Bind.hpp"
#include "Compile/Expand.hpp"
#include "Compile/LoadStore.hpp"
#include "Compile/Optimise.hpp"
#include "Compile/Order.hpp"
#include "Compile/PassState.hpp"
#include "Compile/Prune.hpp"
#include "Compile/Validate.hpp"
#include "Compile/Zones.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

GraphKey hg::engine::render::graph::keyOf(ref<const Shape> shape_, ref<const FeatureSet> features_, ref<const Settings> settings_) {
	// shortcut: hashes only, a collision reuses the wrong graph; accepted at per-renderer cache scale, upgrade by keying on slot names and sorted features
	auto shape = std::hash<StringView> {}(shape_.name());
	for (const auto& slot : shape_.slots()) {
		shape ^= std::hash<StringView> {}(slot.name) + 0x9E3779B97F4A7C15uLL + (shape << 6) + (shape >> 2);
	}

	return GraphKey { .shape = shape, .features = hashOf(features_), .settings = settings_.hash };
}

Result<Arci<const CompiledGraph>, Vector<engine::diag::Diagnostic>> GraphCompiler::compile(
	ref<const Shape> shape_,
	ref<const BlockRegistry> registry_,
	ref<const FeatureSet> features_,
	ref<const Settings> settings_,
	ref<InterfaceSource> source_
) const {
	using result_type = Result<Arci<const CompiledGraph>, Vector<diag::Diagnostic>>;

	auto expanded = expand(shape_, registry_, features_, settings_.presentTarget);
	if (not expanded.has_value()) {
		return result_type::unexpected(std::move(expanded.error()));
	}

	auto graph = std::move(*expanded);

	const auto failed = [](ref<const Vector<diag::Diagnostic>> diags_) {
		return std::ranges::any_of(diags_, [](const auto& d_) { return d_.severity() == diag::Severity::eError; });
	};

	auto diags = bind(graph, source_);
	if (failed(diags)) {
		return result_type::unexpected(std::move(diags));
	}

	// shortcut: switch checks (RG12) run before prune, so a dead pass can raise them, run them on live passes when prune moves ahead of validate
	std::ranges::move(validate(graph), std::back_inserter(diags));
	std::ranges::move(checkZones(graph), std::back_inserter(diags));
	if (failed(diags)) {
		return result_type::unexpected(std::move(diags));
	}

	prune(graph);
	auto ordered = order(graph);
	optimise(ordered, graph);
	auto lifetimes = graph::lifetimes(ordered, graph);
	auto barriers = deriveBarriers(ordered, graph);
	auto switches = buildSwitchRanges(ordered, graph);

	auto attachments = deriveAttachmentOps(ordered, graph);

	auto states = derivePassStates(ordered, graph);
	if (not states.has_value()) {
		std::ranges::move(states.error(), std::back_inserter(diags));
		return result_type::unexpected(std::move(diags));
	}

	Vector<CompiledReadback> readbacks;
	readbacks.reserve(graph.declaration.readbacks.size());
	for (u32 i = 0u; i < graph.declaration.readbacks.size(); ++i) {
		const auto& declared = graph.declaration.readbacks[i];
		const auto at = std::ranges::find(ordered, declared.pass);
		assertrt(at != ordered.end());
		readbacks.push_back(
			CompiledReadback {
				.handle = ReadbackHandle { i },
				.name = declared.name,
				.source = declared.source,
				.target = declared.target,
				.position = static_cast<u32>(at - ordered.begin())
			}
		);
	}

	return result_type::expected(
		Arci<const CompiledGraph> {
			Arci<CompiledGraph>::create(
				keyOf(shape_, features_, settings_),
				std::move(graph),
				std::move(ordered),
				std::move(lifetimes),
				std::move(barriers),
				std::move(switches),
				std::move(*states),
				std::move(diags),
				std::move(attachments),
				std::move(readbacks)
			)
		}
	);
}
