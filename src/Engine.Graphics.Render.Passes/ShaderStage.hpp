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
	/** ASL: the range of one row of a transform over a local box, widened so that rounding never shrinks it. */
	inline constexpr auto spanOfSource = R"ASL(
fn spanOf(row: f32vec4, low: f32vec3, high: f32vec3) -> f32vec2 {
	let a = row.xyz * low;
	let b = row.xyz * high;
	let lo = min(a, b);
	let hi = max(a, b);
	let size = max(abs(a), abs(b));
	let pad = (abs(row.w) + size.x + size.y + size.z) * 0.0000004768371582;
	return f32vec2(row.w + lo.x + lo.y + lo.z - pad, row.w + hi.x + hi.y + hi.z + pad);
}

)ASL"_asl;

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
