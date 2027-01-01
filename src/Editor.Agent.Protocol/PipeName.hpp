#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	/** The client and the editor both name the pipe of a project with this function. */
	[[nodiscard]] extern Result<String, engine::diag::Diagnostic> pipeName(
		ref<const std::filesystem::path> projectRoot_
	);
}
