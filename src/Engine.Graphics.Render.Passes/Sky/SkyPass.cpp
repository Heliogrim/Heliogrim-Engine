#include "SkyPass.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

EffectRef hg::engine::render::graph::makeSkyEffect(ref<const ShaderReader> reader_) {
	return makeStageEffect(reader_, "sky", "skybox/sky.vs.asl", "skybox/sky.fs.asl");
}

void SkyPass::record(ref<PassContext> context_) {
	const auto pipeline = context_.pipeline();
	if (pipeline == nullptr) {
		throw std::runtime_error("SkyPass recorded without a pipeline.");
	}

	struct Camera {
		math::mat4 mvp;
		math::mat4 proj;
		math::mat4 view;
	};

	const Camera camera { _inputs->projection * _inputs->view, _inputs->projection, _inputs->view };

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

	auto info = cmd::RenderingInfo {};
	info.colors.push_back(context_.attachment(whole(_color), vk::ImageLayout::eColorAttachmentOptimal));
	info.depth = context_.attachment(whole(_depth), vk::ImageLayout::eDepthStencilReadOnlyOptimal);
	const auto extent = context_.extent(_color);
	info.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } };
	context_.beginRendering(std::move(info));

	auto& commands = context_.commands();
	commands.bindPipeline(pipeline);
	commands.bindUniformData(accel::lang::SymbolId::from("view"sv), std::as_bytes(std::span { &camera, 1uz }));
	commands.bindSampler(accel::lang::SymbolId::from("mat-static-0-sampler"sv), sampler);
	commands.drawDispatch(1uL, 0uL, 36uL, 0uL);
	commands.endRendering();
}
