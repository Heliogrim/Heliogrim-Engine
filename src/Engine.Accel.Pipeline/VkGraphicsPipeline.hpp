#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#include "GraphicsPipeline.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
#endif

namespace hg::engine::accel {
	class VkGraphicsPipeline final :
		public InheritMeta<VkGraphicsPipeline, GraphicsPipeline> {
	public:
		using this_type = VkGraphicsPipeline;

	public:
		VkGraphicsPipeline(mref<smr<const AccelerationEffect>> effect_, sptr<graphics::Device> device_);

		~VkGraphicsPipeline() override;

	private:
		void tidy();

	public:
		void setStageDerivat(const size_t idx_, mref<smr<StageDerivat>> derivat_);

	private:
		sptr<graphics::Device> _device;

	public:
		_::VkGraphicsPipelineLayout _vkPipeLayout;
		_::VkGraphicsPipeline _vkPipe;

	public:
		void setVkPipeLayout(mref<_::VkGraphicsPipelineLayout> vkPipeLayout_);

		void setVkPipe(mref<_::VkGraphicsPipeline> vkPipe_);

		// Warning: Temporary
	public:
		Vector<_::VkDescriptorSetLayout> _vkDescLayouts;
	};
}
