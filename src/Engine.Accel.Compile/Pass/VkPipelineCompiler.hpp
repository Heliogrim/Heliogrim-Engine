#pragma once

#include <Engine.Common/Sal.hpp>
#include <Engine.Graphics/API/__vkFwd.hpp>

#include "PassCompiler.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace vk {
	struct PhysicalDeviceLimits;
	struct PhysicalDeviceVulkan12Properties;
	struct PushConstantRange;
}

namespace hg::engine::accel {
	struct DepthStencilBinds {
		u8 depthLoad : 1 = 0;
		u8 depthStore : 1 = 0;
		u8 stencilLoad : 1 = 0;
		u8 stencilStore : 1 = 0;

		constexpr DepthStencilBinds() noexcept = default;

		constexpr DepthStencilBinds(const bool val_) {
			depthLoad = val_;
			depthStore = val_;
			stencilLoad = val_;
			stencilStore = val_;
		}
	};

	/**/

	class VkPipelineCompiler final :
		public PassCompiler {
	public:
		using this_type = VkPipelineCompiler;

	public:
		VkPipelineCompiler();

		~VkPipelineCompiler() override;

	private:
		_::VkPipelineCache _cache {};

	public:
		/** Not owned; must outlive every compile. Pipeline creation is internally synchronised against it. */
		void setPipelineCache(const _::VkPipelineCache cache_) noexcept;

	public:
		[[nodiscard]] smr<const AccelerationPipeline> compile(
			ref<const smr<const class EffectSpecification>> specifications_,
			mref<smr<AccelerationPipeline>> source_,
			ref<const PipelineArtifact> artifact_,
			ptr<CreationFeedback> feedback_
		) const override;

		[[nodiscard]] Opt<String> unsupported(ref<const PipelineArtifact> artifact_) const override;

	public:
		/** Pure comparison of the layout's descriptor counts (runtime arrays count as their bound) against the limits. */
		[[nodiscard]] static bool fitsDescriptorLimits(ref<const vk::PhysicalDeviceLimits> limits_, ref<const struct BindLayout> layout_) noexcept;

		/** Totals of a bindless layout, all sets, against the update-after-bind limits; true for any other layout. */
		[[nodiscard]] static bool fitsUpdateAfterBindLimits(
			ref<const vk::PhysicalDeviceVulkan12Properties> props_,
			ref<const struct BindLayout> layout_
		) noexcept;

	private:
		smr<class VkComputePipeline> linkVk(
			mref<struct ComputePassSpecification> specification_,
			mref<smr<class VkComputePipeline>> pass_,
			ref<const PipelineArtifact> artifact_,
			ptr<CreationFeedback> feedback_
		) const;

		smr<class VkGraphicsPipeline> linkVk(
			mref<struct GraphicsPassSpecification> specification_,
			mref<smr<class VkGraphicsPipeline>> pass_,
			ref<const PipelineArtifact> artifact_,
			ptr<CreationFeedback> feedback_
		) const;

		smr<class VkMeshPipeline> linkVk(
			mref<struct MeshPassSpecification> specification_,
			mref<smr<class VkMeshPipeline>> pass_
		) const;

		smr<class VkRaytracingPipeline> linkVk(
			mref<struct RaytracingPassSpecification> specification_,
			mref<smr<class VkRaytracingPipeline>> pass_
		) const;
	};
}
