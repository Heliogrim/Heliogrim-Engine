// textual <cstddef> (offsetof) must precede any import, or its GMF copy collides
#include <cstddef>

/**/

#include "DirectionalShadowPass.hpp"

#include "DirectionalShadowBlock.hpp"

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

EffectRef hg::engine::render::graph::makeDirectionalShadowEffect(const ShaderReaderRef reader_) {
	const std::array vertexInputs { VertexInput { "vertex-position", 0uL, static_cast<u32>(offsetof(graphics::vertex, position)) } };
	return makeStageEffect(reader_, "shadowDir", "shadow/shadowDir.vs.asl", "shadow/shadowDir.fs.asl", vertexInputs);
}

DirectionalShadowPass::DirectionalShadowPass(const ResourceHandle shadow_, const nmpt<const SceneInputs> inputs_) :
	_shadow(shadow_),
	_inputs(inputs_) {}

void DirectionalShadowPass::record(ref<PassContext> context_) {
	const auto pipeline = context_.pipeline();
	if (pipeline == nullptr) {
		throw std::runtime_error("DirectionalShadowPass recorded without a pipeline.");
	}

	auto& commands = context_.commands();
	commands.bindData("view"sv, std::as_bytes(std::span { &_inputs->sunShadow, 1uz }));

	for (auto cascade = 0uL; cascade < graphics::cascadeCount; ++cascade) {
		struct Push {
			u32 cascade;
		};

		const auto push = Push { cascade };

		auto info = cmd::RenderingInfo {};
		info.depth = context_.attachment(
			ResourceView { _shadow, Range { 0uL, 1uL }, Range { cascade, 1uL }, vk::ImageAspectFlagBits::eDepth },
			vk::ImageLayout::eDepthAttachmentOptimal
		);
		const auto extent = context_.extent(_shadow);
		info.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } };
		context_.beginRendering(std::move(info));

		commands.bindPipeline(pipeline);
		commands.pushConstants(0uL, std::as_bytes(std::span { &push, 1uz }));

		for (const auto& draw : _inputs->draws) {
			commands.bindIndexBuffer(draw.indices);
			commands.bindVertexBuffer(draw.vertices);
			commands.drawStaticMeshIdx(1uL, draw.instance, draw.indexCount / 3uL, 0uL);
		}

		commands.endRendering();
	}
}
