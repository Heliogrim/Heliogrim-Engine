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
		explicit VkComputePipeline(mref<smr<const AccelerationEffect>> effect_) noexcept :
			InheritMeta(std::move(effect_)),
			_vkPipeLayout(nullptr),
			_vkPipe(nullptr) {}

		// shortcut: pipeline handles are not destroyed, destroy them again once linkVk creates compute pipelines
		~VkComputePipeline() override = default;

	public:
		_::VkComputePipelineLayout _vkPipeLayout;
		_::VkComputePipeline _vkPipe;

		// Warning: Temporary
	public:
		Vector<_::VkDescriptorSetLayout> _vkDescLayouts;
	};
}
