#include "ShaderStage.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Accel.Lang;
import Engine.Logging;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

smr<accel::Stage> hg::engine::render::graph::parseStage(
	const ShaderReaderRef reader_,
	const StringView path_,
	const accel::StageFlagBits stage_,
	const accel::lang::ir::EntryKind entry_,
	const std::span<const VertexInput> vertexInputs_
) {
	const auto source = reader_(path_);
	if (not source.has_value()) {
		return {};
	}

	return parseStage(path_, accel::lang::AslSource { *source }, reader_, stage_, entry_, vertexInputs_);
}

smr<accel::Stage> hg::engine::render::graph::parseStage(
	const StringView name_,
	const accel::lang::AslSource source_,
	const ShaderReaderRef includes_,
	const accel::StageFlagBits stage_,
	const accel::lang::ir::EntryKind entry_,
	const std::span<const VertexInput> vertexInputs_
) {
	using namespace accel::lang;

	auto parsed = ir::parseModule(name_, source_.text(), entry_, ir::ModuleResolver { includes_ });
	if (not parsed.has_value()) {
		for (const auto& diagnostic : parsed.error()) {
			IM_CORE_ERRORF("Shader stage '{}': {}", name_, diagnostic.message());
		}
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
