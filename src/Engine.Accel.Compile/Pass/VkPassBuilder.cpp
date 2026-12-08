#include "VkPassBuilder.hpp"

#include "../Profile/EffectProfile.hpp"
#include "../Spec/EffectSpecification.hpp"

import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Core;

using namespace hg::engine::accel;
using namespace hg;

VkPassBuilder::VkPassBuilder() = default;

VkPassBuilder::~VkPassBuilder() = default;

smr<AccelerationPipeline> VkPassBuilder::build(
	mref<smr<const AccelerationEffect>> effect_,
	cref<smr<const class EffectSpecification>> specifications_,
	cref<smr<const class EffectProfile>> profile_
) const noexcept {
	//assert(specifications_.getGraphicsSpec().renderPass);
	switch (specifications_->pipelineKind()) {
		case PipelineKind::eGraphics: {
			return make_smr<VkGraphicsPipeline>(
				new VkGraphicsPipeline(std::move(effect_), engine::Graphics::get()->getCurrentDevice())
			);
		}
		case PipelineKind::eCompute: {
			return make_smr<VkComputePipeline>(
				new VkComputePipeline(std::move(effect_), engine::Graphics::get()->getCurrentDevice())
			);
		}
		default: {
			return nullptr;
		}
	}
}
