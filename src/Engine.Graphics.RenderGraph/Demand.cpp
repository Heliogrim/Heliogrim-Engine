#include "Demand.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

Demand::Demand(ref<const GraphPolicy> policy_) :
	_releaseDelay(policy_.blockReleaseDelayFrames),
	_lastWanted(),
	_effective(),
	_changed(false) {}

Demand::~Demand() = default;

// shortcut: observe and effective() rebuild and copy a FeatureSet per frame, keep a sorted set in place if demand shows in frame profiles
void Demand::observe(ref<const FeatureSet> wanted_, const u64 frame_) {
	for (const auto& feature : wanted_) {
		_lastWanted.insert_or_assign(feature, frame_);
	}

	// A frame number that went backwards counts as zero elapsed rather than wrapping.
	std::erase_if(_lastWanted, [&](const auto& entry_) { return frame_ > entry_.second && frame_ - entry_.second >= _releaseDelay; });

	auto next = _lastWanted | std::views::keys | std::ranges::to<FeatureSet>();
	std::ranges::sort(next, {}, &FeatureId::name);

	_changed = next != _effective;
	_effective = std::move(next);
}

FeatureSet Demand::effective() const {
	return _effective;
}

bool Demand::shapeChangeDue() const {
	return _changed;
}
