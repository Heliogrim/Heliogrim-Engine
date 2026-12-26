#pragma once

#include <Engine.Graphics.Render.Passes/Ibl/BrdfLutPass.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** One ASL stage with its interface mirrored onto the intermediate; null if `reader_` lacks `path_` or it does not parse. */
	[[nodiscard]] smr<accel::Stage> parseStage(
		const ShaderReaderRef reader_,
		const StringView path_,
		const accel::StageFlagBits stage_,
		const accel::lang::ir::EntryKind entry_,
		const std::span<const VertexInput> vertexInputs_ = {}
	);
}
