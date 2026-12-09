#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::accel {
	/**
	 * @details Destroys and nulls the pipeline, its layout and the descriptor layouts.
	 *
	 * A null device means the handles are not owned (test rigs); the Device object can also outlive Graphics::destroy(),
	 * which destroys the vk::Device and leaves it null.
	 */
	template <typename Pipe_, typename Layout_>
	void tidyVkPipeline(
		ref<const sptr<graphics::Device>> device_,
		ref<Pipe_> pipe_,
		ref<Layout_> layout_,
		ref<Vector<_::VkDescriptorSetLayout>> descLayouts_
	) {
		if (device_ == nullptr || not device_->vkDevice()) {
			return;
		}

		if (pipe_) {
			device_->vkDevice().destroyPipeline(reinterpret_cast<VkPipeline>(pipe_));
			pipe_ = nullptr;
		}

		if (layout_) {
			device_->vkDevice().destroyPipelineLayout(reinterpret_cast<VkPipelineLayout>(layout_));
			layout_ = nullptr;
		}

		for (auto&& layout : descLayouts_) {
			device_->vkDevice().destroyDescriptorSetLayout(reinterpret_cast<VkDescriptorSetLayout>(layout));
		}
		descLayouts_.clear();
	}
}
