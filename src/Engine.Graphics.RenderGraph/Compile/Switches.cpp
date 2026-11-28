#include "Switches.hpp"

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] bool within(
		ref<const Declaration> decl_,
		ref<const Opt<BranchRef>> scope_,
		const u32 branching_,
		const Opt<u32> branch_ = None
	);

	[[nodiscard]] ResourceView trackedView(ref<const Declaration> decl_, ref<const DeclaredAccess> access_, const bool isRead_);

	[[nodiscard]] bool touches(
		ref<const Declaration> decl_,
		ref<const Vector<DeclaredAccess>> accesses_,
		ref<const ResourceView> view_,
		const bool isRead_
	);

	[[nodiscard]] AccessFlags accessIn(ref<const Declaration> decl_, ref<const DeclaredPass> pass_, ref<const ResourceView> view_);

	[[nodiscard]] Opt<u32> switchBelow(ref<const Declaration> decl_, ref<const Opt<BranchRef>> scope_, ref<const DeclaredPass> pass_);

	struct Builder {
		ref<const Vector<PassHandle>> ordered;
		ref<const ExpandedGraph> graph;
		Vector<SwitchRange> result {};
		/** Indexed by position, each derived from the state its branch entered with. */
		Vector<BarrierSet> beforePass = Vector<BarrierSet>(ordered.size());

		[[nodiscard]] ref<const Declaration> decl() const noexcept {
			return graph.declaration;
		}

		[[nodiscard]] ref<const DeclaredPass> passAt(const u32 position_) const {
			return decl().passes[ordered[position_].index];
		}

		/** The view's first use after `last_`, outside the switch, read as join state; a later switch's strictest first use wins (a write beats a read, ties to the lowest branch). */
		[[nodiscard]] Opt<std::pair<PassKind, AccessFlags>> joinUse(
			const u32 switch_,
			const u32 last_,
			ref<const ResourceView> view_
		) const {
			const auto member = FindIf(
				ordered,
				[&](const auto& pass_) { return within(decl(), decl().passes[pass_.index].scope, switch_); }
			);
			for (u32 position = last_ + 1u; position < ordered.size(); ++position) {
				const auto& pass = passAt(position);
				const auto access = accessIn(decl(), pass, view_);
				if (access.unwrap == 0 || exclusive(decl(), ordered[position].index, member->index)) {
					continue;
				}

				// A use in a later switch: each branch's first use competes, the strictest decides.
				const auto& chain = branchesOf(decl(), pass.scope);
				const auto outward = chain | std::views::reverse;
				const auto later = FindIf(
					outward,
					[&](const auto& ref_) {
						return not decl().branchings[ref_.branching].diverge && not within(
							decl(),
							decl().passes[member->index].scope,
							ref_.branching
						);
					}
				);
				if (later == outward.end()) {
					return std::pair { pass.kind, access };
				}

				Opt<std::pair<PassKind, AccessFlags>> strictest {};
				for (u32 branch = 0u; branch < decl().branchings[later->branching].branches; ++branch) {
					for (u32 inner = position; inner < ordered.size(); ++inner) {
						const auto& candidate = passAt(inner);
						if (const auto use = accessIn(decl(), candidate, view_); use.unwrap != 0 && within(
							decl(),
							candidate.scope,
							later->branching,
							branch
						)) {
							if (not strictest.has_value() || (not isWriteAccess(strictest->second) && isWriteAccess(use))) {
								strictest = std::pair { candidate.kind, use };
							}

							break;
						}
					}
				}

				if (strictest.has_value()) {
					return strictest;
				}
			}

			return None;
		}

		/** Steps `states_` over the positions of one scope, recording every switch it meets. */
		void walk(
			ref<ResourceStates> states_,
			ref<const Vector<u32>> positions_,
			ref<const Opt<BranchRef>> scope_,
			ref<const Opt<u32>> parent_
		) {
			for (u32 at = 0u; at < positions_.size();) {
				const auto inner = switchBelow(decl(), scope_, passAt(positions_[at]));
				// A switch split by its edges is RG0012; a later fragment of it steps as plain passes rather than as a second SwitchRange.
				const bool split = inner.has_value() && std::ranges::any_of(
					result,
					[&](const auto& range_) { return range_.switchIndex == *inner; }
				);
				if (not inner.has_value() || split) {
					auto range = deriveRange(std::move(states_), std::span { &ordered[positions_[at]], 1uz }, graph);
					beforePass[positions_[at]] = std::move(range.beforePass.front());
					states_ = std::move(range.end);
					++at;
					continue;
				}

				Vector<u32> members {};
				for (; at < positions_.size() && within(decl(), passAt(positions_[at]).scope, *inner); ++at) {
					members.push_back(positions_[at]);
				}

				states_ = take(*inner, std::move(states_), members, scope_, parent_);
			}
		}

		/** Whether a write ahead of the switch reaches its first member on every path for `view_`. */
		[[nodiscard]] bool preSwitch(ref<const Vector<u32>> members_, ref<const ResourceView> view_) const {
			for (u32 position = 0u; position < members_.front(); ++position) {
				const auto writer = ordered[position].index;
				const auto first = ordered[members_.front()].index;
				if (touches(decl(), passAt(position).writes, view_, false) && not exclusive(decl(), writer, first) && reachesEveryPath(
					decl(),
					writer,
					first,
					view_.handle
				)) {
					return true;
				}
			}

			return false;
		}

		/**
		 * Per mip, each run of layers any member touches, split wherever member accesses, pre-switch writes or the join use
		 * change, so overlap tests on a run hold for each of its layers. Untouched subresources keep their state through the switch.
		 */
		// shortcut: walks members twice and allocates per subresource, compile miss only; merge the walks if switch compile shows in profiles
		[[nodiscard]] Vector<ResourceView> touchedViews(
			const u32 switch_,
			ref<const ResourceStates> entry_,
			ref<const Vector<u32>> members_
		) const {
			Vector<ResourceView> result {};
			Vector<u64> last {};
			for (u32 idx = 0u; idx < entry_.size(); ++idx) {
				if (not entry_[idx].has_value()) {
					continue;
				}

				const auto& entry = *entry_[idx];
				for (u32 mip = 0u; mip < entry.mips; ++mip) {
					for (u32 layer = 0u; layer < entry.layers; ++layer) {
						const ResourceView one { ResourceHandle { idx }, Range { mip, 1u }, Range { layer, 1u }, entry.aspect };
						Vector<u64> signature {};
						for (const auto position : members_) {
							signature.push_back(static_cast<u64>(accessIn(decl(), passAt(position), one).unwrap));
						}

						if (std::ranges::all_of(signature, [](const u64 access_) { return access_ == 0u; })) {
							continue;
						}

						signature.push_back(preSwitch(members_, one) ? 1u : 0u);
						const auto use = joinUse(switch_, members_.back(), one);
						signature.push_back(use.has_value() ? static_cast<u64>(use->first) + 1u : 0u);
						signature.push_back(use.has_value() ? static_cast<u64>(use->second.unwrap) : 0u);

						if (not result.empty() && result.back().handle == one.handle && result.back().mips.first == mip &&
							result.back().layers.first + result.back().layers.count == layer && signature == last) {
							++result.back().layers.count;
						} else {
							result.push_back(one);
							last = std::move(signature);
						}
					}
				}
			}

			return result;
		}

		[[nodiscard]] ResourceStates take(
			const u32 switch_,
			ref<const ResourceStates> entry_,
			ref<const Vector<u32>> members_,
			ref<const Opt<BranchRef>> scope_,
			ref<const Opt<u32>> parent_
		) {
			const auto& branching = decl().branchings[switch_];
			const auto slot = result.size();
			result.push_back(
				SwitchRange {
					.switchIndex = switch_,
					.parentTable = parent_,
					.parentBranch = scope_.has_value() ? SomeVal<u32>(scope_->branch) : None,
					.branchPasses = Vector<Range>(branching.branches, Range { members_.back() + 1u, 0u }),
					.branchExit = Vector<BarrierSet>(branching.branches),
					.unwritten = Vector<Vector<UnwrittenAction>>(branching.branches)
				}
			);

			// Every subresource any branch touches, read or written, is joined.
			const auto joined = touchedViews(switch_, entry_, members_);
			const auto writtenIn = [&](ref<const Vector<u32>> positions_, ref<const ResourceView> view_) {
				return std::ranges::any_of(
					positions_,
					[&](const auto position_) { return touches(decl(), passAt(position_).writes, view_, false); }
				);
			};
			// The passes after the switch that read the joined version, up to the next write of the view.
			const auto readersOf = [&](ref<const ResourceView> view_) {
				Vector<PassHandle> readers {};
				for (u32 position = members_.back() + 1u; position < ordered.size(); ++position) {
					if (touches(decl(), passAt(position).reads, view_, true)) {
						readers.push_back(ordered[position]);
					}

					if (touches(decl(), passAt(position).writes, view_, false) && not exclusive(
						decl(),
						ordered[position].index,
						ordered[members_.front()].index
					)) {
						break;
					}
				}

				return readers;
			};

			ResourceStates lowest {};
			for (u32 branch = 0u; branch < branching.branches; ++branch) {
				Vector<u32> positions {};
				for (const auto position : members_) {
					if (within(decl(), passAt(position).scope, switch_, branch)) {
						positions.push_back(position);
					}
				}

				if (not positions.empty()) {
					// order() and optimise() keep each switch a block of contiguous branches (blockReady) unless edges force it apart.
					result[slot].branchPasses[branch] = Range { positions.front(), static_cast<u32>(positions.size()) };
				}

				auto states = entry_;
				walk(states, positions, Opt<BranchRef> { BranchRef { switch_, branch } }, SomeVal<u32>(static_cast<u32>(slot)));

				for (const auto& view : joined) {
					const auto& resource = decl().resources[view.handle.index % decl().resources.size()];
					const bool unwrittenHere = writtenIn(members_, view) && not writtenIn(positions, view) && not preSwitch(members_, view);
					if (unwrittenHere && (resource.unwritten == Unwritten::eClear || resource.unwritten == Unwritten::eSkipReaders)) {
						result[slot].unwritten[branch].push_back(
							UnwrittenAction { view.handle, view, resource.unwritten, readersOf(view) }
						);
					}

					BarrierSet set {};
					if (const auto use = joinUse(switch_, members_.back(), view); use.has_value()) {
						set = settle(states, view, layoutOf(use->second), stageOf(use->first, use->second), accessOf(use->second));
					} else if (resource.lifetime != Lifetime::eTransient && resource.resting.has_value()) {
						const auto& resting = resource.resting.value();
						set = settle(states, view, resting.layout, stageOf(PassKind::eGraphics, resting.access), accessOf(resting.access));
					}

					std::ranges::move(set.images, std::back_inserter(result[slot].branchExit[branch].images));
					std::ranges::move(set.buffers, std::back_inserter(result[slot].branchExit[branch].buffers));
				}

				// Every joined view now sits in its join state in each branch, the rest as at entry, so the lowest branch's state is the join state.
				if (branch == 0u) {
					lowest = std::move(states);
				}
			}

			return lowest;
		}
	};
}

Vector<SwitchRange> hg::engine::render::graph::buildSwitchRanges(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_) {
	auto builder = Builder { ordered_, graph_ };
	auto states = initialStates(graph_);
	const auto positions = std::views::iota(0u, static_cast<u32>(ordered_.size())) | std::ranges::to<Vector<u32>>();
	builder.walk(states, positions, None, None);
	return std::move(builder.result);
}

RangeBarriers hg::engine::render::graph::deriveSwitched(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_) {
	auto builder = Builder { ordered_, graph_ };
	auto states = initialStates(graph_);
	const auto positions = std::views::iota(0u, static_cast<u32>(ordered_.size())) | std::ranges::to<Vector<u32>>();
	builder.walk(states, positions, None, None);
	return RangeBarriers { .beforePass = std::move(builder.beforePass), .end = std::move(states) };
}

/**/

namespace {
	[[nodiscard]] bool within(
		ref<const Declaration> decl_,
		ref<const Opt<BranchRef>> scope_,
		const u32 branching_,
		const Opt<u32> branch_
	) {
		return std::ranges::any_of(
			branchesOf(decl_, scope_),
			[&](const auto& ref_) { return ref_.branching == branching_ && (not branch_.has_value() || ref_.branch == *branch_); }
		);
	}

	/** The view as the barrier pass tracks it: a version-0 read of a history resource sits on the pseudo resource `index + resources.size()`. */
	[[nodiscard]] ResourceView trackedView(ref<const Declaration> decl_, ref<const DeclaredAccess> access_, const bool isRead_) {
		auto view = access_.view;
		if (isRead_ && access_.version.n == 0uL && decl_.resources[view.handle.index].lifetime == Lifetime::eHistory) {
			view.handle.index += static_cast<u32>(decl_.resources.size());
		}

		return view;
	}

	[[nodiscard]] bool touches(
		ref<const Declaration> decl_,
		ref<const Vector<DeclaredAccess>> accesses_,
		ref<const ResourceView> view_,
		const bool isRead_
	) {
		return std::ranges::any_of(accesses_, [&](const auto& access_) { return overlaps(trackedView(decl_, access_, isRead_), view_); });
	}

	[[nodiscard]] AccessFlags accessIn(ref<const Declaration> decl_, ref<const DeclaredPass> pass_, ref<const ResourceView> view_) {
		auto result = AccessFlags {};
		for (const auto* accesses : { &pass_.reads, &pass_.writes }) {
			for (const auto& access : *accesses) {
				if (overlaps(trackedView(decl_, access, accesses == &pass_.reads), view_)) {
					result = result | access.access;
				}
			}
		}

		return result;
	}

	/** The outermost switch strictly inside `scope_` that holds the pass, if any. */
	[[nodiscard]] Opt<u32> switchBelow(ref<const Declaration> decl_, ref<const Opt<BranchRef>> scope_, ref<const DeclaredPass> pass_) {
		auto result = Opt<u32> {};
		for (const auto& outer : branchesOf(decl_, pass_.scope)) {
			if (scope_.has_value() && outer.branching == scope_->branching && outer.branch == scope_->branch) {
				break;
			}

			if (not decl_.branchings[outer.branching].diverge) {
				result = outer.branching;
			}
		}

		return result;
	}
}
