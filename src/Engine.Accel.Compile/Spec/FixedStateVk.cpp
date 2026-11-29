#include "FixedStateVk.hpp"

#include <cassert>

#include <Engine.Graphics/API/VkTranslate.hpp>

import Engine.Graphics.Types;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] ::vk::BlendFactor vkBlendFactor(const BlendFactor factor_) noexcept;

	[[nodiscard]] ::vk::BlendOp vkBlendOp(const BlendOp op_) noexcept;

	[[nodiscard]] ::vk::SampleCountFlagBits vkSamples(const u8 samples_) noexcept;
}

GraphicsPassSpecification engine::accel::toVkSpecification(ref<const FixedState> state_) {

	const auto& raster = state_.raster;

	auto spec = GraphicsPassSpecification {
		.depthCompareOp = raster.depthCompareOp,
		.stencilCompareOp = raster.stencilCompareOp,
		.stencilFailOp = raster.stencilFailOp,
		.stencilPassOp = raster.stencilPassOp,
		.stencilDepthFailOp = raster.stencilDepthFailOp,
		.stencilCompareMask = std::bitset<32>(raster.stencilCompareMask),
		.stencilWriteMask = std::bitset<32>(raster.stencilWriteMask),
		.primitiveTopology = raster.topology,
		.faceCulling = raster.culling,
		.faceMode = raster.mode,
		.faceWinding = raster.winding,
		.pass = {}
	};

	auto rendering = DynamicRenderingSpecification {
		.depthFormat = graphics::api::vkTranslateFormat(state_.depthFormat),
		.stencilFormat = graphics::api::vkTranslateFormat(state_.stencilFormat),
		.samples = vkSamples(state_.samples),
		.viewMask = state_.viewMask
	};

	rendering.colorFormats.reserve(state_.colorFormats.size());
	for (const auto format : state_.colorFormats) {
		rendering.colorFormats.push_back(graphics::api::vkTranslateFormat(format));
	}

	spec.rendering = std::move(rendering);

	spec.blendState.reserve(raster.blend.size());
	for (const auto& blend : raster.blend) {
		if (not blend.enabled) {
			if (blend.writeMask == 0xFu) {
				spec.blendState.emplace_back();

			} else {
				spec.blendState.push_back(
					BlendState {
						.defaulted = false,
						.vkState = ::vk::PipelineColorBlendAttachmentState {
							VK_FALSE, {}, {}, {}, {}, {}, {},
							static_cast<::vk::ColorComponentFlags>(blend.writeMask)
						}
					}
				);
			}

			continue;
		}

		spec.blendState.push_back(
			BlendState {
				.defaulted = false,
				.vkState = ::vk::PipelineColorBlendAttachmentState {
					VK_TRUE,
					vkBlendFactor(blend.srcColor),
					vkBlendFactor(blend.dstColor),
					vkBlendOp(blend.colorOp),
					vkBlendFactor(blend.srcAlpha),
					vkBlendFactor(blend.dstAlpha),
					vkBlendOp(blend.alphaOp),
					static_cast<::vk::ColorComponentFlags>(blend.writeMask)
				}
			}
		);
	}

	return spec;
}

/**/

namespace {
	[[nodiscard]] ::vk::BlendFactor vkBlendFactor(const BlendFactor factor_) noexcept {
		switch (factor_) {
			case BlendFactor::eZero: return ::vk::BlendFactor::eZero;
			case BlendFactor::eOne: return ::vk::BlendFactor::eOne;
			case BlendFactor::eSrcAlpha: return ::vk::BlendFactor::eSrcAlpha;
			case BlendFactor::eOneMinusSrcAlpha: return ::vk::BlendFactor::eOneMinusSrcAlpha;
		}

		return ::vk::BlendFactor::eOne;
	}

	[[nodiscard]] ::vk::BlendOp vkBlendOp(const BlendOp op_) noexcept {
		switch (op_) {
			case BlendOp::eAdd: return ::vk::BlendOp::eAdd;
		}

		return ::vk::BlendOp::eAdd;
	}

	[[nodiscard]] ::vk::SampleCountFlagBits vkSamples(const u8 samples_) noexcept {
		switch (samples_) {
			case 1u: return ::vk::SampleCountFlagBits::e1;
			case 2u: return ::vk::SampleCountFlagBits::e2;
			case 4u: return ::vk::SampleCountFlagBits::e4;
			case 8u: return ::vk::SampleCountFlagBits::e8;
			default: break;
		}

		// shortcut: release builds turn an unsupported count into 1x while the key keeps it, reject the count when FixedState is validated against device limits
		assert(samples_ == 1u);
		return ::vk::SampleCountFlagBits::e1;
	}
}
