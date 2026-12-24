#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cli;
import Engine.Common;
#endif

namespace hg::editor {
	struct EditorArguments {
		u32 trace = 0u;
	};

	inline constexpr auto editorCommand = engine::cli::command<EditorArguments>(
		"",
		"Heliogrim editor.",
		engine::cli::option<&EditorArguments::trace>(
			"trace",
			"Record a trace for this many seconds; 0 records nothing.",
			engine::cli::range(0u, 3600u)
		)
	);
}
