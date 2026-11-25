#include "Zones.hpp"

#include "Barriers.hpp"
#include "Order.hpp"

import Engine.Diagnostics;
import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] bool inDiverge(ref<const Declaration> decl_, const u32 left_, const u32 right_);

	[[nodiscard]] bool isWrite(ref<const DeclaredPass> pass_, ref<const DeclaredAccess> access_);
}

Vector<Vector<bool>> hg::engine::render::graph::reachability(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto count = decl.passes.size();
	auto next = Vector<Vector<u32>>(count);
	for (const auto& edge : edges(graph_)) {
		const auto& to = decl.passes[edge.to.index];
		const bool readsFrom = std::ranges::any_of(
			to.reads,
			[&](const auto& read_) {
				return std::ranges::contains(decl.passes[edge.from.index].writes, read_.version, &DeclaredAccess::version);
			}
		);
		// A write-after-read only orders siblings when `to` writes the version right after the one `from` reads.
		const bool fromReads = std::ranges::any_of(
			decl.passes[edge.from.index].reads,
			[&](const auto& read_) {
				return read_.version.handle == edge.resource &&
					std::ranges::contains(to.writes, Version { read_.version.handle, read_.version.n + 1u }, &DeclaredAccess::version);
			}
		);
		// Version order between sibling writers is declaration order, not a dependency.
		if (inDiverge(decl, edge.from.index, edge.to.index) && not readsFrom && not fromReads) {
			continue;
		}

		next[edge.from.index].push_back(edge.to.index);
	}

	return reachClosure(next);
}

Vector<engine::diag::Diagnostic> hg::engine::render::graph::checkZones(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto reach = reachability(graph_);
	auto diags = Vector<diag::Diagnostic> {};

	for (u32 left = 0u; left < decl.passes.size(); ++left) {
		for (u32 right = left + 1u; right < decl.passes.size(); ++right) {
			if (not inDiverge(decl, left, right)) {
				continue;
			}

			const auto& lp = decl.passes[left];
			const auto& rp = decl.passes[right];
			const auto ordered = reach[left][right] || reach[right][left];
			auto reported = false;
			for (const auto* la : { &lp.reads, &lp.writes }) {
				for (const auto& a : *la) {
					for (const auto* ra : { &rp.reads, &rp.writes }) {
						for (const auto& b : *ra) {
							if (reported || not overlaps(a.view, b.view)) {
								continue;
							}

							const auto write = isWrite(lp, a) || isWrite(rp, b);
							if (write ? ordered : layoutOf(a.access) == layoutOf(b.access)) {
								continue;
							}

							reported = true;
							diags.push_back(
								diag::Diagnostic::error(
									codes::rg("diverge-access-conflict"),
									write ?
									std::format(
										"passes '{}' and '{}' access '{}' in branches of one diverge, one writing, with no order between them",
										lp.name,
										rp.name,
										decl.resources[a.view.handle.index].name
									) :
									std::format(
										"passes '{}' and '{}' read '{}' in branches of one diverge in different layouts",
										lp.name,
										rp.name,
										decl.resources[a.view.handle.index].name
									)
								).at(locate(b.where)).label(locate(a.where), "also accessed here")
								.note(
									write ?
									"order the passes through a resource, or touch disjoint mips, layers or aspects" :
									"read it with one access kind in every branch"
								)
							);
						}
					}
				}
			}
		}
	}

	return diags;
}

/**/

namespace {
	[[nodiscard]] bool inDiverge(ref<const Declaration> decl_, const u32 left_, const u32 right_) {
		const auto split = splitAt(decl_, decl_.passes[left_].scope, decl_.passes[right_].scope);
		return split.has_value() && decl_.branchings[*split].diverge;
	}

	[[nodiscard]] bool isWrite(ref<const DeclaredPass> pass_, ref<const DeclaredAccess> access_) {
		return std::ranges::any_of(pass_.writes, [&](const auto& write_) { return &write_ == &access_; });
	}
}
