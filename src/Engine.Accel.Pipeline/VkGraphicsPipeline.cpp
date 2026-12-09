#include "VkGraphicsPipeline.hpp"
#include "VkPipelineTidy.hpp"

#include <Engine.Accel.Pipeline/Stage/StageDerivat.hpp>

import std;

using namespace hg::engine::accel;
using namespace hg;

VkGraphicsPipeline::VkGraphicsPipeline(mref<smr<const AccelerationEffect>> effect_, sptr<graphics::Device> device_) :
	InheritMeta(std::move(effect_)),
	_device(std::move(device_)),
	_vkPipeLayout(nullptr),
	_vkPipe(nullptr) {}

VkGraphicsPipeline::~VkGraphicsPipeline() {
	tidy();
}

void VkGraphicsPipeline::tidy() {
	tidyVkPipeline(_device, _vkPipe, _vkPipeLayout, _vkDescLayouts);
}

void VkGraphicsPipeline::setStageDerivat(const size_t idx_, mref<smr<StageDerivat>> derivat_) {

	if (idx_ > _stages.size()) {
		throw std::runtime_error("");
	}

	auto where = _stages.begin() + idx_;
	_stages.insert(where, std::move(derivat_));
}

void VkGraphicsPipeline::setVkPipeLayout(mref<_::VkGraphicsPipelineLayout> vkPipeLayout_) {
	_vkPipeLayout = std::move(vkPipeLayout_);
}

void VkGraphicsPipeline::setVkPipe(mref<_::VkGraphicsPipeline> vkPipe_) {
	_vkPipe = std::move(vkPipe_);
}
