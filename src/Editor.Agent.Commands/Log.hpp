#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import std;
#endif

namespace hg::editor::agent {
	struct LogQuery {
		u32 limit = 50u;
		/* empty: lines of all levels */
		Optional<hg::LogLevel> level;
		StringView contains;
	};

	/* Reads the end of the file only and drops every line which holds one of the secrets. */
	[[nodiscard]] Result<engine::cli::Outcome, engine::diag::Diagnostic> writeLog(
		ref<CommandOutput> out_,
		ref<const std::filesystem::path> file_,
		std::span<const String> secrets_,
		ref<const LogQuery> query_
	);
}
