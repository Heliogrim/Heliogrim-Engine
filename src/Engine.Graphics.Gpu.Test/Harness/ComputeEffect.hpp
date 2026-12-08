#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
#endif

namespace hg::test::gpu {
	/**
	 * @details One output element per input: `dst[i] = src[i] * 3 + i` for `i < count.n`, local size 64.
	 */
	inline constexpr static StringView smokeComputeSource =
		"@input (mode = bind, id = \"src\", class = storage, access = read) block src { u32[] values; };\n"
		"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
		"@input (mode = bind, id = \"count\", class = push) block count { u32 n; };\n"
		"@compute (local_size = [64, 1, 1])\n"
		"fn main() {\n"
		"\tlet i = global_invocation_id.x;\n"
		"\tif (i < count.n) { dst.values[i] = src.values[i] * 3u + i; }\n"
		"}\n";

	/** Parses `source_` as a compute stage and wraps it in a one-stage effect; empty on a parse failure. */
	[[nodiscard]] engine::render::graph::EffectRef makeComputeEffect(StringView name_, StringView source_);
}
