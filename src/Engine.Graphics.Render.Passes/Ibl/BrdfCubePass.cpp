#include "BrdfCubePass.hpp"

#include <Engine.Accel.Pipeline/VkGraphicsPipeline.hpp>

import Engine.Accel.Command;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

EffectRef hg::engine::render::graph::makeBrdfPrefilterEffect(ref<const ShaderReader> reader_) {
	return makeBrdfEffect(reader_, "brdf-prefilter", "brdf/cubeGen.vs.asl", "brdf/brdfPref.gen.fs.asl");
}

EffectRef hg::engine::render::graph::makeBrdfIrradianceEffect(ref<const ShaderReader> reader_) {
	return makeBrdfEffect(reader_, "brdf-irradiance", "brdf/cubeGen.vs.asl", "brdf/brdfIrrad.gen.fs.asl");
}

void BrdfCubePass::record(ref<PassContext> context_) {
	const auto pipeline = context_.pipeline();
	if (pipeline == nullptr) {
		throw std::runtime_error("BrdfCubePass recorded without a pipeline.");
	}
	if (_onRecord) {
		_onRecord();
	}

	const auto* const graphics = static_cast<const accel::GraphicsPipeline*>(pipeline.get());
	auto& cmd = context_.commands();
	for (u32 mip = 0uL; mip < _mips; ++mip) {
		const auto edge = std::max<u32>(_size >> mip, 1u);
		// legacy: roughness runs 0..1 over the mips, 32 samples
		const struct {
			f32 roughness;
			u32 samples;
		} push { static_cast<f32>(mip) / static_cast<f32>(_mips - 1uL), brdfPrefilterSamples };

		for (u32 face = 0uL; face < 6uL; ++face) {
			cmd::RenderingInfo info {};
			info.colors.push_back(
				cmd::RenderingAttachment {
					context_.view(ResourceView { _handle, Range { mip, 1uL }, Range { face, 1uL }, vk::ImageAspectFlagBits::eColor }),
					vk::ImageLayout::eColorAttachmentOptimal,
					vk::AttachmentLoadOp::eDontCare,
					vk::AttachmentStoreOp::eStore,
					{}
				}
			);
			info.area = vk::Rect2D { { 0L, 0L }, { edge, edge } };
			cmd.beginRendering(std::move(info));
			cmd.lambda(
				[graphics, edge, push, roughness = _roughness](ref<accel::AccelCommandBuffer> c_) {
					c_.bindPipeline(nmpt<const accel::GraphicsPipeline> { graphics });
					c_.vkCommandBuffer().setViewport(0uL, vk::Viewport { 0.F, 0.F, static_cast<f32>(edge), static_cast<f32>(edge), 0.F, 1.F });
					c_.vkCommandBuffer().setScissor(0uL, vk::Rect2D { { 0L, 0L }, { edge, edge } });
					if (roughness) {
						c_.vkCommandBuffer().pushConstants(
							reinterpret_cast<const vk::PipelineLayout&>(static_cast<const accel::VkGraphicsPipeline*>(graphics)->_vkPipeLayout),
							vk::ShaderStageFlagBits::eFragment,
							0uL,
							sizeof(push),
							&push
						);
					}
					c_.vkCommandBuffer().draw(36uL, 1uL, 0uL, 0uL);
				}
			);
			cmd.endRendering();
		}
	}
}
