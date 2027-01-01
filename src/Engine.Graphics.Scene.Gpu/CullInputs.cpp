module Engine.Graphics.Scene.Gpu;

import Engine.Asserts;
import Engine.Common;
import std;

import :Batches;
import :CullInputs;
import :Nodes;
import :Slots;
import :Views;

using namespace hg::engine::graphics::scene;
using namespace hg;

CullInputs hg::engine::graphics::scene::makeCullInputs(
	const std::span<const ViewRecord> views_,
	const std::span<const BatchUnit> units_,
	ref<const NodeList> nodes_,
	const u64 pairLimit_
) {
	auto out = CullInputs {};

	auto counts = 0uLL;
	const auto draws = drawLimits(views_, nodes_);
	for (const auto& batch : batchViews(views_, units_, nodes_, pairLimit_)) {
		const auto firstView = static_cast<u32>(out.views.size());
		auto pairs = 0uLL;

		for (const auto view : batch.views) {
			out.views.push_back(views_[view]);
			out.viewOf.push_back(view);
			// The item counter of a view has 32 bits.
			::hg::assertrt(draws[view].items <= u32_max);

			const auto shadow = (views_[view].flags & 15u) == static_cast<u32>(ViewKind::eShadow);
			const auto [slotFirst, slotCount] = nodes_.slots.slotsOf(shadow);
			out.ranges.push_back(
				CullViewRange {
					.first = static_cast<u32>(pairs),
					.capacity = static_cast<u32>(draws[view].pairs),
					.itemCapacity = static_cast<u32>(draws[view].items),
					.slotFirst = slotFirst,
					.slotCount = slotCount,
					.countFirst = static_cast<u32>(counts),
					.indexCapacity = nodes_.slots.indexCapacity,
					.binCount = nodes_.slots.binCount
				}
			);
			pairs += draws[view].pairs;
			counts += slotCount;
		}

		::hg::assertrt(pairs <= pairLimit_ && pairs <= u32_max && counts <= u32_max);
		out.pairCapacity = std::max(out.pairCapacity, static_cast<u32>(pairs));
		out.batches.emplace_back(batch.viewGroup, firstView, static_cast<u32>(batch.views.size()));
	}

	out.slotCountCapacity = static_cast<u32>(counts);

	for (const auto block : nodes_.blocks) {
		::hg::assertrt(block < escapedNodeBit);
		out.roots.push_back(block);
	}

	for (auto i = 0u; i < nodes_.escaped.size(); ++i) {
		out.roots.push_back(escapedNodeBit | i);
	}

	::hg::assertrt(out.roots.size() <= maxBatchNodes);
	out.escaped = nodes_.escaped;

	return out;
}
