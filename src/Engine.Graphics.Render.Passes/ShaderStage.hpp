#pragma once

#include <Engine.Graphics.Render.Passes/ShaderReader.hpp>
#include <Engine.Graphics.Render.Passes/VertexInput.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** One ASL stage with its interface mirrored onto the intermediate; null if `reader_` lacks `path_` or it does not parse. */
	[[nodiscard]] Arc<accel::Stage> parseStage(
		const ShaderReaderRef reader_,
		const StringView path_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_,
		const std::span<const VertexInput> vertexInputs_ = {}
	);

	/** As above over `source_`, `name_` naming it in diagnostics; `includes_` resolves its `#include`s. */
	[[nodiscard]] Arc<accel::Stage> parseStage(
		const StringView name_,
		const accel::lang::AslSource source_,
		const ShaderReaderRef includes_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_,
		const std::span<const VertexInput> vertexInputs_ = {}
	);

	/** A one-stage compute effect of the joined `pieces_`; null if the source does not parse. */
	[[nodiscard]] EffectRef makeComputeEffect(
		const StringView name_,
		const std::initializer_list<accel::lang::AslSource> pieces_
	);
}
