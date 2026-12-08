#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#include "ComputePipeline.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
#endif

namespace hg::engine::accel {
	class VkComputePipeline final :
		public InheritMeta<VkComputePipeline, ComputePipeline> {
	public:
		using this_type = VkComputePipeline;

	public:
		VkComputePipeline(mref<smr<const AccelerationEffect>> effect_, sptr<graphics::Device> device_);

		~VkComputePipeline() override;

	private:
		sptr<graphics::Device> _device;

	public:
		_::VkComputePipelineLayout _vkPipeLayout;
		_::VkComputePipeline _vkPipe;

		// Warning: Temporary
	public:
		Vector<_::VkDescriptorSetLayout> _vkDescLayouts;

	private:
		void tidy();
	};
}
