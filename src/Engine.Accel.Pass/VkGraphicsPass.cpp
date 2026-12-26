#include "VkGraphicsPass.hpp"

import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Core;
import Engine.Reflect;
import std;

using namespace hg::engine::accel;
using namespace hg;

VkGraphicsPass::~VkGraphicsPass() noexcept {
	tidy();
}

void VkGraphicsPass::tidy() {

	if (not _vkGraphicsPass) {
		return;
	}

	const auto* const device = engine::Graphics::get()->getCurrentDevice().get();
	device->vkDevice().destroyRenderPass(reinterpret_cast<VkRenderPass>(std::exchange(_vkGraphicsPass, nullptr)));

	// Will be done implicitly by destructor
	// _attachments.clear();
	// _references.clear();
	// _dependencies.clear();
	// _correlationMasks.clear();
	// _viewMasks.clear();
}

bool VkGraphicsPass::compatible(cref<AccelerationPipeline> pipeline_) const noexcept {

	const auto vkPipe = Cast<VkGraphicsPipeline>(&pipeline_);
	if (not vkPipe) {
		return false;
	}

	// Only the pipeline type is checked, not whether formats, samples or subpass match this pass.
	return true;
}
