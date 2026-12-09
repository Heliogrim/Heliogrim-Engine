#include "PipelineKind.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

Opt<PipelineKind> engine::accel::pipelineKindOf(const std::span<const StageFlagBits> flags_) {

	if (not std::ranges::contains(flags_, StageFlagBits::eCompute)) {
		return SomeVal(PipelineKind::eGraphics);
	}

	return flags_.size() == 1uz ? SomeVal(PipelineKind::eCompute) : Opt<PipelineKind> { None };
}

Opt<PipelineKind> engine::accel::pipelineKindOf(ref<const AccelerationEffect> effect_) {

	auto flags = Vector<StageFlagBits> {};
	for (const auto& stage : effect_.getStages()) {
		flags.push_back(stage->getFlagBits());
	}

	return pipelineKindOf(std::span<const StageFlagBits> { flags });
}
