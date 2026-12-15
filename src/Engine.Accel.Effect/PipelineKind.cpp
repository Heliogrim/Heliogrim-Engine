#include "PipelineKind.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	template <std::ranges::forward_range Flags_>
	[[nodiscard]] Opt<PipelineKind> kindOf(Flags_&& flags_) {

		if (not std::ranges::contains(flags_, StageFlagBits::eCompute)) {
			return SomeVal(PipelineKind::eGraphics);
		}

		return std::ranges::distance(flags_) == 1z ? SomeVal(PipelineKind::eCompute) : Opt<PipelineKind> { None };
	}
}

Opt<PipelineKind> engine::accel::pipelineKindOf(const std::span<const StageFlagBits> flags_) {
	return kindOf(flags_);
}

Opt<PipelineKind> engine::accel::pipelineKindOf(ref<const AccelerationEffect> effect_) {
	/* a view, not a container: this runs per pass per frame */
	return kindOf(effect_.getStages() | std::views::transform([](const auto& stage_) { return stage_->getFlagBits(); }));
}
