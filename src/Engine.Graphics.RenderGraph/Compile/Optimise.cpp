#include "Optimise.hpp"

#include "Order.hpp"

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	// The design leaves the weights open; both count one.
	constexpr u32 layoutChangeWeight = 1u;
	constexpr u32 attachmentSwitchWeight = 1u;

	using LayoutState = std::map<u32, vk::ImageLayout>;

	/** What one pass does to the walk: the layout it needs per resource and its colour+depth attachment set. */
	struct Facts {
		LayoutState layouts;
		Vector<u32> attachments;
		bool graphics;
	};

	struct State {
		LayoutState layouts;
		Vector<u32> attachments;
	};

	struct Cost {
		u32 layoutChanges;
		u32 attachmentSwitches;

		[[nodiscard]] u32 total() const noexcept {
			return layoutChanges * layoutChangeWeight + attachmentSwitches * attachmentSwitchWeight;
		}
	};

	// shortcut: coarse access-to-layout mapping local to the reorder rule, Task 7 owns the real layout table.
	vk::ImageLayout layoutOf(const AccessFlags access_) {
		if (access_ & Access::eColorWrite) {
			return vk::ImageLayout::eColorAttachmentOptimal;
		}
		if (access_ & Access::eDepthWrite) {
			return vk::ImageLayout::eDepthStencilAttachmentOptimal;
		}
		if (access_ & Access::eDepthRead) {
			return vk::ImageLayout::eDepthStencilReadOnlyOptimal;
		}
		if (access_ & Access::eSampled) {
			return vk::ImageLayout::eShaderReadOnlyOptimal;
		}
		if (access_ & Access::eTransferSrc) {
			return vk::ImageLayout::eTransferSrcOptimal;
		}
		if (access_ & Access::eTransferDst) {
			return vk::ImageLayout::eTransferDstOptimal;
		}
		if (access_ & Access::ePresent) {
			return vk::ImageLayout::ePresentSrcKHR;
		}
		return vk::ImageLayout::eGeneral;
	}

	Facts factsOf(ref<const DeclaredPass> pass_) {
		Facts facts { .layouts = {}, .attachments = {}, .graphics = pass_.kind == PassKind::eGraphics };
		// A write wins over a read of the same resource within one pass.
		for (const auto* accesses : { &pass_.reads, &pass_.writes }) {
			for (const auto& access : *accesses) {
				facts.layouts[access.view.handle.index] = layoutOf(access.access);
			}
		}
		for (const auto& write : pass_.writes) {
			if (write.access & Access::eColorWrite || write.access & Access::eDepthWrite) {
				facts.attachments.push_back(write.view.handle.index);
			}
		}
		std::ranges::sort(facts.attachments);
		facts.attachments.erase(std::ranges::unique(facts.attachments).begin(), facts.attachments.end());
		return facts;
	}

	/** Read-only: what the pass would add on top of the state. */
	Cost measure(ref<const State> state_, ref<const Facts> facts_) {
		Cost cost { 0u, 0u };
		for (const auto& [resource, layout] : facts_.layouts) {
			const auto found = state_.layouts.find(resource);
			cost.layoutChanges += found != state_.layouts.end() && found->second != layout ? 1u : 0u;
		}
		// Passes without attachments (compute, transfer) do not break a render pass.
		if (facts_.graphics && not facts_.attachments.empty() && not state_.attachments.empty() && facts_.attachments != state_.attachments) {
			cost.attachmentSwitches = 1u;
		}
		return cost;
	}

	void apply(ref<State> state_, ref<const Facts> facts_) {
		for (const auto& [resource, layout] : facts_.layouts) {
			state_.layouts[resource] = layout;
		}
		if (facts_.graphics && not facts_.attachments.empty()) {
			state_.attachments = facts_.attachments;
		}
	}

	Cost walk(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
		State state {};
		Cost sum { 0u, 0u };
		for (const auto pass : order_) {
			const auto facts = factsOf(graph_.declaration.passes[pass.index]);
			const auto step = measure(state, facts);
			sum.layoutChanges += step.layoutChanges;
			sum.attachmentSwitches += step.attachmentSwitches;
			apply(state, facts);
		}
		return sum;
	}
}

u32 hg::engine::render::graph::layoutChanges(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
	return walk(graph_, order_).layoutChanges;
}

u32 hg::engine::render::graph::cost(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
	return walk(graph_, order_).total();
}

void hg::engine::render::graph::optimise(ref<Vector<PassHandle>> order_, ref<const ExpandedGraph> graph_) {
	const auto& passes = graph_.declaration.passes;
	Vector<bool> inOrder(passes.size(), false);
	for (const auto pass : order_) {
		inOrder[pass.index] = true;
	}

	Vector<u32> waiting(passes.size(), 0u);
	Vector<Vector<u32>> successors(passes.size());
	for (const auto& edge : edges(graph_)) {
		if (inOrder[edge.from.index] && inOrder[edge.to.index]) {
			++waiting[edge.to.index];
			successors[edge.from.index].push_back(edge.to.index);
		}
	}

	Vector<Facts> facts {};
	for (const auto& pass : passes) {
		facts.push_back(factsOf(pass));
	}
	const auto rank = slotRanks(graph_);

	const auto incoming = order_;
	Vector<bool> done(passes.size(), false);
	State state {};
	order_.clear();
	while (order_.size() < incoming.size()) {
		Opt<PassHandle> best = None;
		std::tuple<u32, u32, u32> bestKey {};
		for (const auto candidate : incoming) {
			if (done[candidate.index] || waiting[candidate.index] != 0u) {
				continue;
			}
			// Lowest cost first; exact ties follow slot rank, then declaration order.
			const std::tuple key { measure(state, facts[candidate.index]).total(), rank[candidate.index], candidate.index };
			if (not best.has_value() || key < bestKey) {
				best = candidate;
				bestKey = key;
			}
		}
		if (not best.has_value()) {
			// shortcut: a cycle leaves no ready pass; keep the incoming order, validate reports the cycle.
			order_ = incoming;
			return;
		}
		apply(state, facts[best->index]);
		done[best->index] = true;
		order_.push_back(*best);
		for (const auto successor : successors[best->index]) {
			--waiting[successor];
		}
	}

	if (cost(graph_, order_) > cost(graph_, incoming)) {
		order_ = incoming;
	}
}
