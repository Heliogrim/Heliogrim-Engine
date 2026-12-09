#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::test::gpu {
	struct ParsedStage {
		smr<engine::accel::lang::Intermediate> intermediate;
		String diagnostics;
	};

	/** Parses one stage below `HG_TEST_SHADER_ROOT`; null `intermediate` and the rendered diagnostics on failure. */
	[[nodiscard]] ParsedStage parseStage(StringView name_, StringView source_, engine::accel::lang::ir::EntryKind entry_);
}
