module Engine.Graphics.Scene.Gpu;

import Engine.Asserts;
import Engine.Common;
import std;

import :Batches;
import :Nodes;

using namespace hg::engine::graphics::scene;
using namespace hg;

Vector<ViewBatch> hg::engine::graphics::scene::batchViews(
	const std::span<const ViewRecord> views_,
	const std::span<const BatchUnit> units_,
	ref<const NodeList> nodes_,
	const u64 instanceLimit_
) {
	for (const auto& unit : units_) {
		::hg::assertrt(unit.viewCount >= 1u && unit.viewCount <= maxBatchViews);
		::hg::assertrt(u64 { unit.firstView } + unit.viewCount <= views_.size());
	}

	// Without a limit no block has to be tested.
	const auto limits = instanceLimit_ == std::numeric_limits<u64>::max() ?
		Vector<u32>(views_.size(), 0u) :
		instanceLimits(views_, nodes_);

	auto out = Vector<ViewBatch> {};
	// Per batch the sum of its `instanceLimits`.
	auto sums = Vector<u64> {};

	for (const auto& unit : units_) {
		auto instances = u64 { 0u };
		for (const auto limit : std::span { limits }.subspan(unit.firstView, unit.viewCount)) {
			instances += limit;
		}

		auto at = 0uz;
		while (at < out.size() && (
			out[at].viewGroup != unit.viewGroup ||
			out[at].views.size() + unit.viewCount > maxBatchViews ||
			sums[at] + instances > instanceLimit_
		)) {
			++at;
		}

		if (at == out.size()) {
			out.emplace_back(unit.viewGroup);
			sums.push_back(0u);
		}

		for (auto i = 0u; i < unit.viewCount; ++i) {
			out[at].views.push_back(unit.firstView + i);
		}

		sums[at] += instances;
	}

	return out;
}
