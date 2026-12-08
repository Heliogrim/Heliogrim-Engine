#include "VkComputePipeline.hpp"
#include "VkPipelineTidy.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

VkComputePipeline::VkComputePipeline(mref<smr<const AccelerationEffect>> effect_, sptr<graphics::Device> device_) :
	InheritMeta(std::move(effect_)),
	_device(std::move(device_)),
	_vkPipeLayout(nullptr),
	_vkPipe(nullptr) {}

VkComputePipeline::~VkComputePipeline() {
	tidy();
}

void VkComputePipeline::tidy() {
	tidyVkPipeline(_device, _vkPipe, _vkPipeLayout, _vkDescLayouts);
}
