#include "Order.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] bool in(ref<const Declaration> decl_, const u32 pass_, const u32 branching_, const Opt<u32> branch_ = None);
}

Vector<u32> hg::engine::render::graph::slotRanks(ref<const ExpandedGraph> graph_) {
	const auto& passes = graph_.declaration.passes;
	const auto count = static_cast<u32>(passes.size());
	const auto unplaced = static_cast<u32>(graph_.slots.size()) * 3u;

	// The best (earliest) slot anchor of each pass; passes without one go last.
	auto rank = Vector<u32>(count, unplaced);
	for (u32 idx = 0u; idx < count; ++idx) {
		for (const auto& placement : passes[idx].placements) {
			const auto slot = static_cast<u32>(std::ranges::find(graph_.slots, placement.slot) - graph_.slots.begin());
			const auto within = placement.placement == Placement::eBefore ? 0u : (placement.placement == Placement::eIn ? 1u : 2u);
			rank[idx] = std::min(rank[idx], slot * 3u + within);
		}
	}

	return rank;
}

bool hg::engine::render::graph::blockReady(
	ref<const Declaration> decl_,
	ref<const Vector<Edge>> edges_,
	ref<const Vector<bool>> placed_,
	ref<const Vector<bool>> pending_,
	const u32 candidate_
) {
	const auto count = static_cast<u32>(placed_.size());
	for (u32 sw = 0u; sw < decl_.branchings.size(); ++sw) {
		const auto& branching = decl_.branchings[sw];
		if (branching.diverge) {
			continue;
		}

		const auto any = [&](ref<const Vector<bool>> marks_, const Opt<u32> branch_) {
			return std::ranges::any_of(
				std::views::iota(0u, count),
				[&](const u32 idx_) { return marks_[idx_] && in(decl_, idx_, sw, branch_); }
			);
		};
		const auto started = any(placed_, None);
		const auto inside = in(decl_, candidate_, sw);
		if (started && any(pending_, None)) {
			// An open switch admits only its own passes, and an open branch only its own.
			if (not inside) {
				return false;
			}

			for (u32 branch = 0u; branch < branching.branches; ++branch) {
				if (any(placed_, branch) && any(pending_, branch) && not in(decl_, candidate_, sw, branch)) {
					return false;
				}
			}

		} else if (inside && not started) {
			// A switch opens only once every outside input of any of its passes is placed.
			for (const auto& edge : edges_) {
				if (pending_[edge.from.index] && in(decl_, edge.to.index, sw) && not in(decl_, edge.from.index, sw)) {
					return false;
				}
			}
		}
	}

	return true;
}

Vector<std::pair<u32, u32>> hg::engine::render::graph::forcedInterleaves(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto count = static_cast<u32>(decl.passes.size());
	auto next = Vector<Vector<u32>>(count);
	for (const auto& edge : edges(graph_)) {
		if (graph_.live[edge.from.index] && graph_.live[edge.to.index]) {
			next[edge.from.index].push_back(edge.to.index);
		}
	}

	const auto reach = reachClosure(next);

	auto result = Vector<std::pair<u32, u32>> {};
	for (u32 sw = 0u; sw < decl.branchings.size(); ++sw) {
		if (decl.branchings[sw].diverge) {
			continue;
		}

		const auto members = std::views::iota(0u, count) | std::views::filter(
				[&](const u32 idx_) { return graph_.live[idx_] && in(decl, idx_, sw); }
			)
			| std::ranges::to<Vector<u32>>();
		for (u32 pass = 0u; pass < count; ++pass) {
			if (not graph_.live[pass] || in(decl, pass, sw)) {
				continue;
			}

			const auto after = std::ranges::any_of(members, [&](const u32 member_) { return reach[member_][pass]; });
			const auto before = std::ranges::any_of(members, [&](const u32 member_) { return reach[pass][member_]; });
			if (after && before) {
				result.emplace_back(sw, pass);
			}
		}
	}

	return result;
}

Vector<std::pair<u32, u32>> hg::engine::render::graph::switchCycles(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto count = static_cast<u32>(decl.passes.size());
	const auto switches = static_cast<u32>(decl.branchings.size());
	const auto all = edges(graph_);

	// Every switch branch is a scope of its own, as is the top level; sibling switches only ever share their nearest scope.
	auto scopes = Vector<Opt<BranchRef>> { None };
	for (u32 sw = 0u; sw < switches; ++sw) {
		for (u32 branch = 0u; not decl.branchings[sw].diverge && branch < decl.branchings[sw].branches; ++branch) {
			scopes.push_back(SomeVal<BranchRef>(sw, branch));
		}
	}

	auto result = Vector<std::pair<u32, u32>> {};
	for (const auto& scope : scopes) {
		// Within the scope, each outermost switch directly below it condenses to one node; a cycle between nodes splits a switch.
		const auto nodeOf = [&](const u32 pass_) -> Opt<u32> {
			auto node = Opt<u32> {};
			auto inside = not scope.has_value();
			for (const auto& outer : branchesOf(decl, decl.passes[pass_].scope)) {
				if (scope.has_value() && outer.branching == scope->branching && outer.branch == scope->branch) {
					inside = true;
					break;
				}

				if (not decl.branchings[outer.branching].diverge) {
					node = SomeVal<u32>(count + outer.branching);
				}
			}

			return inside ? SomeVal<u32>(node.value_or(pass_)) : None;
		};
		auto next = Vector<Vector<u32>>(count + switches);
		for (const auto& edge : all) {
			const auto from = nodeOf(edge.from.index);
			const auto to = nodeOf(edge.to.index);
			if (graph_.live[edge.from.index] && graph_.live[edge.to.index] && from.has_value() && to.has_value() && *from != *to) {
				next[*from].push_back(*to);
			}
		}

		const auto reach = reachClosure(next);
		for (u32 left = 0u; left < switches; ++left) {
			for (u32 right = left + 1u; right < switches; ++right) {
				if (reach[count + left][count + right] && reach[count + right][count + left]) {
					result.emplace_back(left, right);
				}
			}
		}
	}

	return result;
}

Vector<PassHandle> hg::engine::render::graph::order(ref<const ExpandedGraph> graph_) {
	const auto rank = slotRanks(graph_);
	const auto all = edges(graph_);
	// Switches run as blocks where edges allow (validate reports where not).
	return *kahnOrder(
		all,
		graph_.live,
		true,
		[&](const u32 idx_, ref<const Vector<bool>> done_, ref<const Vector<bool>> pending_) {
			return std::pair { not blockReady(graph_.declaration, all, done_, pending_, idx_), rank[idx_] };
		},
		[](const u32) {}
	);
}

/** `result[from][to]` when `to` is reachable from `from` over one or more steps of `next_`. */
Vector<Vector<bool>> hg::engine::render::graph::reachClosure(ref<const Vector<Vector<u32>>> next_) {
	const auto count = next_.size();
	auto reach = Vector<Vector<bool>>(count, Vector<bool>(count, false));
	for (u32 from = 0u; from < count; ++from) {
		auto open = Vector<u32> { from };
		while (not open.empty()) {
			const auto at = open.back();
			open.pop_back();
			for (const auto to : next_[at]) {
				if (not reach[from][to]) {
					reach[from][to] = true;
					open.push_back(to);
				}
			}
		}
	}

	return reach;
}

/**/

namespace {
	[[nodiscard]] bool in(ref<const Declaration> decl_, const u32 pass_, const u32 branching_, const Opt<u32> branch_) {
		return std::ranges::any_of(
			branchesOf(decl_, decl_.passes[pass_].scope),
			[&](const auto& ref_) { return ref_.branching == branching_ && (not branch_.has_value() || ref_.branch == *branch_); }
		);
	}
}
