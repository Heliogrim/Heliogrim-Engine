module;
module Engine.Observability.Tool;

import std;
import Engine.Common;

using namespace hg::engine::obs::tool;
using namespace hg;

FrameStats hg::engine::obs::tool::frameStats(const std::span<const u64> frameTimesNs_) {
	if (frameTimesNs_.empty()) {
		return FrameStats {};
	}

	Vector<u64> sorted { frameTimesNs_.begin(), frameTimesNs_.end() };
	std::ranges::sort(sorted);

	const auto count = sorted.size();
	const auto rank = [&](const u64 percent_) { return sorted[(percent_ * count + 99uz) / 100uz - 1uz]; };
	return FrameStats { count, rank(50uz), rank(95uz), rank(99uz), sorted.back() };
}
