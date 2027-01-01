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
	const u64 pairLimit_,
	const u32 drawCountLimit_
) {
	auto out = CullInputs {};

	const auto draws = drawLimits(views_, nodes_);
	for (const auto& batch : batchViews(views_, units_, nodes_, pairLimit_)) {
		const auto firstView = static_cast<u32>(out.views.size());
		auto pairs = 0uLL;

		for (const auto view : batch.views) {
			out.views.push_back(views_[view]);
			out.viewOf.push_back(view);
			// The item counter of a view has 32 bits.
			::hg::assertrt(draws[view].items <= u32_max);

			out.ranges.push_back(
				CullViewRange {
					.first = static_cast<u32>(pairs),
					.capacity = static_cast<u32>(draws[view].pairs),
					.itemCapacity = static_cast<u32>(draws[view].items)
				}
			);
			pairs += draws[view].pairs;
		}

		::hg::assertrt(pairs <= pairLimit_ && pairs <= u32_max);
		out.pairCapacity = std::max(out.pairCapacity, static_cast<u32>(pairs));
		out.batches.emplace_back(batch.viewGroup, firstView, static_cast<u32>(batch.views.size()));
	}

	layOutDraws(out, nodes_.slots, drawCountLimit_);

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

void hg::engine::graphics::scene::layOutDraws(
	ref<CullInputs> inputs_,
	ref<const SlotLayout> slots_,
	const u32 drawCountLimit_
) {
	::hg::assertrt(drawCountLimit_ != 0u);
	::hg::assertrt(inputs_.ranges.size() == inputs_.views.size());

	inputs_.drawCountLimit = drawCountLimit_;
	inputs_.drawBins.clear();

	auto splits = 0uLL;
	auto mainBins = 0u;
	auto mainSplits = 0uLL;
	for (const auto& range : slots_.ranges) {
		inputs_.drawBins.emplace_back(range.first, range.capacity, static_cast<u32>(splits), range.bin);
		splits += (u64 { range.capacity } + drawCountLimit_ - 1u) / drawCountLimit_;
		if (range.bin < shadowSlotBit) {
			++mainBins;
			mainSplits = splits;
		}
	}

	auto counts = 0uLL;
	auto groups = 0uLL;
	auto drawCounts = 0uLL;
	for (const auto& [view, range] : std::views::zip(inputs_.views, inputs_.ranges)) {
		const auto shadow = viewKindOf(view) == ViewKind::eShadow;
		const auto [slotFirst, slotCount] = slots_.slotsOf(shadow);
		::hg::assertrt(slotCount <= maxScanSlots);

		range.slotFirst = slotFirst;
		range.slotCount = slotCount;
		range.countFirst = static_cast<u32>(counts);
		range.indexCapacity = slots_.indexCapacity;
		range.binCount = slots_.binCount;
		range.groupFirst = static_cast<u32>(groups);
		range.drawBinFirst = shadow ? mainBins : 0u;
		range.drawBinCount = shadow ? static_cast<u32>(slots_.ranges.size()) - mainBins : mainBins;
		range.drawCountFirst = static_cast<u32>(drawCounts);

		counts += slotCount;
		groups += scanGroups(slotCount);
		drawCounts += shadow ? splits - mainSplits : mainSplits;
	}

	::hg::assertrt(counts <= u32_max && drawCounts <= u32_max);
	inputs_.slotCountCapacity = static_cast<u32>(counts);
	inputs_.groupCapacity = static_cast<u32>(groups);
	inputs_.drawCountCapacity = static_cast<u32>(drawCounts);
}
