#include "Order.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

Vector<u32> hg::engine::render::graph::slotRanks(ref<const ExpandedGraph> graph_) {
	const auto& passes = graph_.declaration.passes;
	const auto count = static_cast<u32>(passes.size());
	const auto unplaced = static_cast<u32>(graph_.slots.size()) * 3u;

	// The best (earliest) slot anchor of each pass; passes without one go last.
	Vector<u32> rank(count, unplaced);
	for (u32 idx = 0u; idx < count; ++idx) {
		for (const auto& placement : passes[idx].placements) {
			const auto slot = static_cast<u32>(std::ranges::find(graph_.slots, placement.slot) - graph_.slots.begin());
			const auto within = placement.placement == Placement::eBefore ? 0u : (placement.placement == Placement::eIn ? 1u : 2u);
			rank[idx] = std::min(rank[idx], slot * 3u + within);
		}
	}
	return rank;
}

Vector<PassHandle> hg::engine::render::graph::order(ref<const ExpandedGraph> graph_) {
	const auto& passes = graph_.declaration.passes;
	const auto count = static_cast<u32>(passes.size());
	const auto rank = slotRanks(graph_);

	Vector<u32> waiting(count, 0u);
	Vector<Vector<u32>> successors(count);
	for (const auto& edge : edges(graph_)) {
		if (graph_.live[edge.from.index] && graph_.live[edge.to.index]) {
			++waiting[edge.to.index];
			successors[edge.from.index].push_back(edge.to.index);
		}
	}

	Vector<PassHandle> result {};
	Vector<bool> done(count, false);
	for (;;) {
		Opt<u32> next = None;
		bool any = false;
		for (u32 idx = 0u; idx < count; ++idx) {
			if (done[idx] || not graph_.live[idx]) {
				continue;
			}
			any = true;
			// Strict `<` keeps the lower declaration index on equal rank.
			if (waiting[idx] == 0u && (not next.has_value() || rank[idx] < rank[*next])) {
				next = idx;
			}
		}
		if (not any) {
			break;
		}
		if (not next.has_value()) {
			// shortcut: a dependency cycle stalls Kahn; validate reports it, so release the earliest pass instead of dropping passes.
			next = static_cast<u32>(std::ranges::find(done, false) - done.begin());
			while (not graph_.live[*next] || done[*next]) {
				++*next;
			}
		}
		done[*next] = true;
		result.push_back(PassHandle { *next });
		for (const auto successor : successors[*next]) {
			--waiting[successor];
		}
	}
	return result;
}
