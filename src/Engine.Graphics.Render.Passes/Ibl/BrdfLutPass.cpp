#include "BrdfLutPass.hpp"

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

EffectRef hg::engine::render::graph::makeBrdfLutEffect(const ShaderReaderRef reader_) {
	return makeStageEffect(reader_, "brdf-lut", "brdf/brdfLut.gen.vs.asl", "brdf/brdfLut.gen.fs.asl");
}

EffectRef hg::engine::render::graph::makeStageEffect(
	const ShaderReaderRef reader_,
	const StringView name_,
	const StringView vs_,
	const StringView fs_,
	const std::span<const VertexInput> vertexInputs_
) {
	auto vertex = parseStage(reader_, vs_, accel::StageFlagBits::eVertex, accel::lang::ir::EntryKind::eVertex, vertexInputs_);
	auto fragment = parseStage(reader_, fs_, accel::StageFlagBits::eFragment, accel::lang::ir::EntryKind::eFragment);
	if (vertex == nullptr || fragment == nullptr) {
		return {};
	}

	auto guid = Guid {};
	GuidGenerate(guid);
	return make_smr<const accel::AccelerationEffect>(
		new accel::AccelerationEffect {
			std::move(guid), String { name_ }, Vector<smr<accel::Stage>> { std::move(vertex), std::move(fragment) }
		}
	);
}

void BrdfLutPass::record(ref<PassContext> context_) {
	const auto pipeline = context_.pipeline();
	/* the renderer gates on ready(); a silent return would still mark the LUT written */
	if (pipeline == nullptr) {
		throw std::runtime_error("BrdfLutPass recorded without a pipeline.");
	}

	if (_onRecord) {
		_onRecord();
	}

	const auto lut = whole(_handle);
	auto& cmd = context_.commands();

	const auto colors = std::array {
		cmd::RenderingAttachment {
			lut, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eStore, {}
		}
	};
	context_.beginRendering(cmd::RenderingInfo {
		.colors = colors,
		.area = vk::Rect2D { { 0L, 0L }, { brdfLutSize, brdfLutSize } }
	});
	cmd.bindPipeline(pipeline);
	cmd.drawDispatch(1uL, 0uL, 6uL, 0uL);
	cmd.endRendering();
}

/**/
