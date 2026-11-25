#include "Optimise.hpp"

#include "Barriers.hpp"
#include "Order.hpp"

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	// The design leaves the weights open; both count one.
	constexpr u32 layoutChangeWeight = 1u;

	constexpr u32 attachmentSwitchWeight = 1u;

	using LayoutState = DenseMap<u32, vk::ImageLayout>;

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

	Facts factsOf(ref<const DeclaredPass> pass_);

	Cost measure(ref<const State> state_, ref<const Facts> facts_);

	void apply(ref<State> state_, ref<const Facts> facts_);

	Cost walk(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_);
}

u32 hg::engine::render::graph::layoutChanges(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
	return walk(graph_, order_).layoutChanges;
}

u32 hg::engine::render::graph::cost(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
	return walk(graph_, order_).total();
}

void hg::engine::render::graph::optimise(ref<Vector<PassHandle>> order_, ref<const ExpandedGraph> graph_) {
	const auto& passes = graph_.declaration.passes;
	auto inOrder = Vector<bool>(passes.size(), false);
	for (const auto pass : order_) {
		inOrder[pass.index] = true;
	}

	const auto all = edges(graph_);
	auto facts = Vector<Facts> {};
	for (const auto& pass : passes) {
		facts.push_back(factsOf(pass));
	}

	const auto rank = slotRanks(graph_);

	const auto incoming = order_;
	auto state = State {};
	// Switches run as blocks first; then lowest cost; exact ties follow slot rank, then declaration order.
	auto reordered = kahnOrder(
		all,
		inOrder,
		false,
		[&](const u32 idx_, ref<const Vector<bool>> done_, ref<const Vector<bool>> pending_) {
			return std::tuple {
				not blockReady(graph_.declaration, all, done_, pending_, idx_), measure(state, facts[idx_]).total(), rank[idx_]
			};
		},
		[&](const u32 idx_) { apply(state, facts[idx_]); }
	);
	if (not reordered.has_value()) {
		// shortcut: a cycle leaves no ready pass; keep the incoming order, validate reports the cycle.
		return;
	}

	order_ = std::move(*reordered);

	if (cost(graph_, order_) > cost(graph_, incoming)) {
		order_ = incoming;
	}
}

/**/

namespace {
	Facts factsOf(ref<const DeclaredPass> pass_) {
		auto facts = Facts { .layouts = {}, .attachments = {}, .graphics = pass_.kind == PassKind::eGraphics };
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
		auto cost = Cost { 0u, 0u };
		for (const auto& [resource, layout] : facts_.layouts) {
			const auto found = state_.layouts.find(resource);
			cost.layoutChanges += found != state_.layouts.end() && found->second != layout ? 1u : 0u;
		}

		// Passes without attachments (compute, transfer) do not break a render pass.
		if (facts_.graphics && not facts_.attachments.empty() &&
			not state_.attachments.empty() && facts_.attachments != state_.attachments
		) {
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
		auto state = State {};
		auto sum = Cost { 0u, 0u };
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
