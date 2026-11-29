#include "BrdfLutPass.hpp"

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
		const ShaderReaderRef reader_,
		const StringView path_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_,
		const std::span<const VertexInput> vertexInputs_ = {}
	);
}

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

	auto info = cmd::RenderingInfo {};
	info.colors.push_back(
		cmd::RenderingAttachment {
			lut, vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eStore, {}
		}
	);
	info.area = vk::Rect2D { { 0L, 0L }, { brdfLutSize, brdfLutSize } };
	context_.beginRendering(std::move(info));
	cmd.bindPipeline(pipeline);
	cmd.drawDispatch(1uL, 0uL, 6uL, 0uL);
	cmd.endRendering();
}

/**/

namespace {
	[[nodiscard]] smr<accel::Stage> parseStage(
		const ShaderReaderRef reader_,
		const StringView path_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_,
		const std::span<const VertexInput> vertexInputs_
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
		for (const auto& [id, location, offset, format] : vertexInputs_) {
			auto var = make_uptr<Variable>();
			var->annotation = make_uptr<VkBindLocationAnnotation>(
				-1L,
				static_cast<s32>(location),
				static_cast<s32>(offset),
				make_uptr<SymbolIdAnnotation>(String { id }),
				format
			);
			scope.inbound.push_back(std::move(var));
		}

		for (auto& entry : ir::computeInterface(*intermediate->ir)) {
			if (entry.implicit || std::ranges::any_of(vertexInputs_, [&entry](const auto& input_) { return input_.id == entry.id; })) {
				continue;
			}

			auto var = make_uptr<Variable>();
			var->annotation = make_uptr<SymbolIdAnnotation>(std::move(entry.id));
			(entry.input ? scope.inbound : scope.outbound).push_back(std::move(var));
		}

		auto stage = make_smr<accel::Stage>(accel::StageFlagBits { stage_ });
		stage->setIntermediate(std::move(intermediate));
		return stage;
	}
}
