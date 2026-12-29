module Engine.Graphics.Scene.Gpu;

import Engine.Asserts;
import Engine.Common;
import std;

import :Batches;
import :CullInputs;
import :Nodes;

using namespace hg::engine::graphics::scene;
using namespace hg;

CullInputs hg::engine::graphics::scene::makeCullInputs(
	const std::span<const ViewRecord> views_,
	const std::span<const BatchUnit> units_,
	ref<const NodeList> nodes_,
	const u64 instanceLimit_
) {
	auto out = CullInputs {};

	const auto limits = instanceLimits(views_, nodes_);
	for (const auto& batch : batchViews(views_, units_, nodes_, instanceLimit_)) {
		const auto firstView = static_cast<u32>(out.views.size());
		auto capacity = 0uLL;

		for (const auto view : batch.views) {
			out.views.push_back(views_[view]);
			out.viewOf.push_back(view);
			out.ranges.emplace_back(static_cast<u32>(capacity), limits[view]);
			capacity += limits[view];
		}

		::hg::assertrt(capacity <= std::numeric_limits<u32>::max());
		out.visibleCapacity = std::max(out.visibleCapacity, static_cast<u32>(capacity));
		out.batches.emplace_back(batch.viewGroup, firstView, static_cast<u32>(batch.views.size()));
	}

	for (const auto block : nodes_.blocks) {
		::hg::assertrt(block < escapedNodeBit);
		out.roots.push_back(block);
	}

	for (auto i = 0u; i < nodes_.escaped.size(); ++i) {
		out.roots.push_back(escapedNodeBit | i);
	}

	out.escaped = nodes_.escaped;

	return out;
}
