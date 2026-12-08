#include "PipelineKind.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

Opt<PipelineKind> engine::accel::pipelineKindOf(ref<const AccelerationEffect> effect_) {

	const auto& stages = effect_.getStages();
	const auto hasCompute = std::ranges::any_of(
		stages,
		[](const auto& stage_) { return stage_->getFlagBits() == StageFlagBits::eCompute; }
	);

	if (not hasCompute) {
		return SomeVal(PipelineKind::eGraphics);
	}

	return stages.size() == 1uz ? SomeVal(PipelineKind::eCompute) : Opt<PipelineKind> { None };
}
