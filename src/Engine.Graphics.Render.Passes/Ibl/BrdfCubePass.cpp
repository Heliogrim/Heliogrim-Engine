#include "BrdfCubePass.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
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

	// legacy (`TmpBrdfPrefPass`): one 90 degree projection and a rotation per face
	auto matrices = std::array<math::mat4, 6> {
		math::mat4::make_identity().rotate(glm::radians(90.F), math::vec3_yaw).rotate(glm::radians(180.F), math::vec3_pitch),
		math::mat4::make_identity().rotate(glm::radians(-90.F), math::vec3_yaw).rotate(glm::radians(180.F), math::vec3_pitch),
		math::mat4::make_identity().rotate(glm::radians(-90.F), math::vec3_pitch),
		math::mat4::make_identity().rotate(glm::radians(90.F), math::vec3_pitch),
		math::mat4::make_identity().rotate(glm::radians(180.F), math::vec3_pitch),
		math::mat4::make_identity().rotate(glm::radians(180.F), math::vec3_roll)
	};
	for (auto& matrix : matrices) {
		matrix = math::perspective(math::pih_f, 1.F, .1F, 512.F) * matrix;
	}

	// legacy `TextureSampler` defaults
	const auto sampler = graphics::SamplerDesc {
		.minFilter = vk::Filter::eLinear,
		.magFilter = vk::Filter::eLinear,
		.mipmapMode = vk::SamplerMipmapMode::eLinear,
		.addressU = vk::SamplerAddressMode::eRepeat,
		.addressV = vk::SamplerAddressMode::eRepeat,
		.addressW = vk::SamplerAddressMode::eClampToEdge,
		.maxAnisotropy = 16.F,
		.minLod = 0.F,
		.maxLod = VK_LOD_CLAMP_NONE,
		.border = vk::BorderColor::eFloatOpaqueBlack
	};
	const auto viewMatrixId = accel::lang::SymbolId::from("view-matrix"sv);
	const auto samplerId = accel::lang::SymbolId::from("skybox-sampler"sv);

	auto& cmd = context_.commands();
	for (u32 mip = 0uL; mip < _mips; ++mip) {
		const auto edge = std::max<u32>(_size >> mip, 1u);
		// legacy: roughness runs 0..1 over the mips, 32 samples
		const struct {
			f32 roughness;
			u32 samples;
		} push { _mips > 1uL ? static_cast<f32>(mip) / static_cast<f32>(_mips - 1uL) : 0.F, brdfPrefilterSamples };

		auto info = cmd::RenderingInfo {};
		info.colors.push_back(
			cmd::RenderingAttachment {
				ResourceView { _handle, Range { mip, 1uL }, Range { 0uL, 6uL }, vk::ImageAspectFlagBits::eColor },
				vk::ImageLayout::eColorAttachmentOptimal,
				vk::AttachmentLoadOp::eDontCare,
				vk::AttachmentStoreOp::eStore,
				{}
			}
		);
		info.area = vk::Rect2D { { 0L, 0L }, { edge, edge } };
		info.viewMask = 0x3FuL;
		cmd.beginRendering(std::move(info));
		cmd.bindPipeline(pipeline);
		cmd.bindUniformData(viewMatrixId, std::as_bytes(std::span { matrices }));
		cmd.bindSampler(samplerId, sampler);
		if (_roughness) {
			cmd.pushConstants(0uL, std::as_bytes(std::span { &push, 1uz }));
		}

		cmd.drawDispatch(1uL, 0uL, 36uL, 0uL);
		cmd.endRendering();
	}
}
