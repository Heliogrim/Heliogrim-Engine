#include "BrdfLutPass.hpp"

import Engine.Accel.Command;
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

namespace {
	[[nodiscard]] smr<accel::Stage> parseStage(
		ref<const ShaderReader> reader_,
		const StringView path_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_
	) {
		using namespace accel::lang;

		const auto source = reader_(path_);
		if (not source.has_value()) {
			return {};
		}

		auto parsed = ir::parseModule(path_, *source, entry_, ir::ModuleResolver { reader_ });
		if (not parsed.has_value()) {
			return {};
		}

		auto intermediate = make_smr<Intermediate>();
		intermediate->ir = make_smr<const ir::Module>(new ir::Module { std::move(parsed).value() });

		// Mirror the declared interface so effect-level symbol enumeration sees it.
		auto& scope = intermediate->rep.globalScope;
		for (auto& entry : ir::computeInterface(*intermediate->ir)) {
			if (entry.implicit) {
				continue;
			}

			auto var = make_uptr<Variable>();
			var->annotation = make_uptr<SymbolIdAnnotation>(std::move(entry.id));
			(entry.input ? scope.inbound : scope.outbound).emplace_back(std::move(var));
		}

		auto stage = make_smr<accel::Stage>(accel::StageFlagBits { stage_ });
		stage->setIntermediate(std::move(intermediate));
		return stage;
	}
}

EffectRef hg::engine::render::graph::makeBrdfLutEffect(ref<const ShaderReader> reader_) {
	return makeBrdfEffect(reader_, "brdf-lut", "brdf/brdfLut.gen.vs.asl", "brdf/brdfLut.gen.fs.asl");
}

EffectRef hg::engine::render::graph::makeBrdfEffect(ref<const ShaderReader> reader_, const StringView name_, const StringView vs_, const StringView fs_) {
	auto vertex = parseStage(reader_, vs_, accel::StageFlagBits::eVertex, accel::lang::ir::EntryKind::eVertex);
	auto fragment = parseStage(reader_, fs_, accel::StageFlagBits::eFragment, accel::lang::ir::EntryKind::eFragment);
	if (vertex == nullptr || fragment == nullptr) {
		return {};
	}

	Guid guid;
	GuidGenerate(guid);
	return make_smr<const accel::AccelerationEffect>(
		new accel::AccelerationEffect { std::move(guid), String { name_ }, Vector<smr<accel::Stage>> { std::move(vertex), std::move(fragment) } }
	);
}

void BrdfLutPass::record(ref<PassContext> context_) {
	const auto pipeline = context_.pipeline();
	/* the renderer gates on ready(); a silent return would still mark the LUT written */
	if (pipeline == nullptr) {
		throw std::runtime_error("BrdfLutPass recorded without a pipeline.");
	}

	const auto lut = whole(_handle);
	const auto image = context_.image(lut);
	const auto view = context_.view(lut);
	auto& cmd = context_.commands();

	cmd::RenderingInfo info {};
	info.colors.push_back(
		cmd::RenderingAttachment { view, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eStore, {} }
	);
	info.area = vk::Rect2D { { 0L, 0L }, { brdfLutSize, brdfLutSize } };
	cmd.beginRendering(std::move(info));
	const auto* const graphics = static_cast<const accel::GraphicsPipeline*>(pipeline.get());
	cmd.lambda(
		[graphics](ref<accel::AccelCommandBuffer> c_) {
			c_.bindPipeline(nmpt<const accel::GraphicsPipeline> { graphics });
			c_.vkCommandBuffer().setViewport(0uL, vk::Viewport { 0.F, 0.F, static_cast<f32>(brdfLutSize), static_cast<f32>(brdfLutSize), 0.F, 1.F });
			c_.vkCommandBuffer().setScissor(0uL, vk::Rect2D { { 0L, 0L }, { brdfLutSize, brdfLutSize } });
			c_.vkCommandBuffer().draw(6uL, 1uL, 0uL, 0uL);
		}
	);
	cmd.endRendering();

	if (_afterDraw) {
		cmd.lambda([image, hook = _afterDraw](ref<accel::AccelCommandBuffer> c_) { hook(c_, image); });
	}
}
