#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pass;
import Engine.Accel.Pipeline;
import Engine.Common;
import vulkan;
#endif

namespace hg::engine::accel {
	struct BlendState {
		bool defaulted = true;
		::vk::PipelineColorBlendAttachmentState vkState;
	};

	struct DepthBias {
		f32 depthBiasConst = -1.F;
		f32 depthBiasSlope = -1.F;
		f32 depthBiasClamp = -1.F;

		[[nodiscard]] explicit operator bool() const noexcept {
			return depthBiasConst != -1.F || depthBiasSlope != -1.F || depthBiasClamp != -1.F;
		}
	};

	/**
	 * @details Attachment signature for dynamic rendering; replaces the render pass when set.
	 */
	struct DynamicRenderingSpecification {
		Vector<::vk::Format> colorFormats;
		::vk::Format depthFormat = ::vk::Format::eUndefined;
		::vk::Format stencilFormat = ::vk::Format::eUndefined;
		::vk::SampleCountFlagBits samples = ::vk::SampleCountFlagBits::e1;

		/** Multiview: bit i renders view i; 0 = no multiview. */
		u32 viewMask = 0uL;
	};

	struct GraphicsPassSpecification {
		/**/

		DepthCompareOp depthCompareOp;
		DepthBias depthBias = {};

		/**/

		StencilCompareOp stencilCompareOp;

		StencilOp stencilFailOp;
		StencilOp stencilPassOp;
		StencilOp stencilDepthFailOp;

		std::bitset<32> stencilCompareMask;
		std::bitset<32> stencilWriteMask;

		/**/

		PrimitiveTopology primitiveTopology;

		FaceCulling faceCulling = FaceCulling::eNone;
		FaceMode faceMode = FaceMode::eFill;
		FaceWinding faceWinding = FaceWinding::eCcw;

		/**/

		// TODO: Remove, because this is just vk requirement
		//smr<pipeline::LORenderPass> renderPass;
		nmpt<const GraphicsPass> pass;

		// Set: build against these formats with no render pass; `pass` is ignored.
		Opt<DynamicRenderingSpecification> rendering = None;

		/**/

		// TODO: Rework
		Vector<BlendState> blendState;
	};
}
