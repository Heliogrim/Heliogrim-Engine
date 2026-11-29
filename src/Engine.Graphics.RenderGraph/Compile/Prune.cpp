#include "Prune.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

void hg::engine::render::graph::prune(ref<ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	auto& live = graph_.live;
	// A pass that writes nothing exists for its side effect (readback, host task), so it roots the liveness.
	live.clear();
	for (const auto& pass : decl.passes) {
		live.push_back(pass.writes.empty());
	}

	const auto sink = [&](const Version version_) {
		const auto& resource = decl.resources[version_.handle.index];
		// Imported, persistent and history resources outlive the frame, so their final version is an export.
		const auto exported = resource.lifetime != Lifetime::eTransient ||
			std::ranges::contains(decl.contributions, version_.handle, &DeclaredContribution::resource);
		return exported && version_.n == resource.versions;
	};

	// A write is needed when a live pass reads it, or a live pass writes over it and may keep part of it.
	const auto needed = [&](const Version version_) {
		if (sink(version_)) {
			return true;
		}

		const auto next = Version { version_.handle, version_.n + 1u };
		for (u32 idx = 0u; idx < decl.passes.size(); ++idx) {
			if (live[idx] && (std::ranges::contains(decl.passes[idx].reads, version_, &DeclaredAccess::version) ||
				std::ranges::contains(decl.passes[idx].writes, next, &DeclaredAccess::version))) {
				return true;
			}
		}

		return false;
	};

	for (bool changed = true; changed;) {
		changed = false;
		for (u32 idx = 0u; idx < decl.passes.size(); ++idx) {
			if (not live[idx] && std::ranges::any_of(decl.passes[idx].writes, needed, &DeclaredAccess::version)) {
				live[idx] = true;
				changed = true;
			}
		}
	}
}
