#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** Per pass, its earliest slot anchor as `slotIndex * 3 + (before 0, in 1, after 2)`; unanchored passes rank last. */
	[[nodiscard]] Vector<u32> slotRanks(ref<const ExpandedGraph> graph_);

	/**
	 * Whether `candidate_` may be ordered next with switches kept as blocks: every open switch, and open branch, holds it, and
	 * every switch it would open has all outside inputs placed. `placed_` marks ordered passes, `pending_` those still to order.
	 */
	[[nodiscard]] bool blockReady(
		ref<const Declaration> decl_,
		ref<const Vector<Edge>> edges_,
		ref<const Vector<bool>> placed_,
		ref<const Vector<bool>> pending_,
		u32 candidate_
	);

	/** `{switch, pass}` pairs where a live pass outside the switch both depends on it and feeds it, so it cannot run as one block. */
	[[nodiscard]] Vector<std::pair<u32, u32>> forcedInterleaves(ref<const ExpandedGraph> graph_);

	/** `{left, right}` outermost switch pairs that each depend on the other, directly or through outside passes. */
	[[nodiscard]] Vector<std::pair<u32, u32>> switchCycles(ref<const ExpandedGraph> graph_);

	/**
	 * Live passes in topological order of `edges()`; ties go to the shape slot order
	 * (`before` ahead of `in` ahead of `after`), then to declaration order.
	 */
	[[nodiscard]] Vector<PassHandle> order(ref<const ExpandedGraph> graph_);

	/** `result[from][to]` when `to` is reachable from `from` over one or more steps of `next_`. */
	[[nodiscard]] Vector<Vector<bool>> reachClosure(ref<const Vector<Vector<u32>>> next_);

	/**
	 * Kahn's loop over the `member_` passes, ordered by `edges_`; each round places the ready pass with the smallest
	 * `key_(pass, placed, pending)` (strict `<`, so the lower index wins ties) and then calls `place_(pass)`.
	 * A dependency cycle either releases the earliest pending pass (`releaseOnCycle_`) or yields `None`.
	 */
	template <typename KeyFn_, typename PlaceFn_>
	[[nodiscard]] Opt<Vector<PassHandle>> kahnOrder(
		ref<const Vector<Edge>> edges_,
		ref<const Vector<bool>> member_,
		const bool releaseOnCycle_,
		KeyFn_&& key_,
		PlaceFn_&& place_
	) {
		using Key = std::invoke_result_t<KeyFn_&, u32, ref<const Vector<bool>>, ref<const Vector<bool>>>;
		const auto count = static_cast<u32>(member_.size());
		auto waiting = Vector<u32>(count, 0u);
		auto successors = Vector<Vector<u32>>(count);
		for (const auto& edge : edges_) {
			if (member_[edge.from.index] && member_[edge.to.index]) {
				++waiting[edge.to.index];
				successors[edge.from.index].push_back(edge.to.index);
			}
		}

		auto result = Vector<PassHandle> {};
		auto done = Vector<bool>(count, false);
		for (;;) {
			auto pending = Vector<bool>(count, false);
			auto any = false;
			for (u32 idx = 0u; idx < count; ++idx) {
				pending[idx] = member_[idx] && not done[idx];
				any = any || pending[idx];
			}

			if (not any) {
				return result;
			}

			Opt<u32> next = None;
			Opt<Key> nextKey = None;
			for (u32 idx = 0u; idx < count; ++idx) {
				if (not pending[idx] || waiting[idx] != 0u) {
					continue;
				}

				auto key = key_(idx, done, pending);
				if (not next.has_value() || key < *nextKey) {
					next = idx;
					nextKey = std::move(key);
				}
			}

			if (not next.has_value()) {
				if (not releaseOnCycle_) {
					return None;
				}

				// shortcut: a dependency cycle stalls Kahn; validate reports it, so release the earliest pass instead of dropping passes.
				next = static_cast<u32>(std::ranges::find(pending, true) - pending.begin());
			}

			done[*next] = true;
			result.push_back(PassHandle { *next });
			place_(*next);
			for (const auto successor : successors[*next]) {
				--waiting[successor];
			}
		}
	}
}
