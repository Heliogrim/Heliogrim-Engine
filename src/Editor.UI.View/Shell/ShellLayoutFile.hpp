#pragma once

#include "ShellLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	[[nodiscard]] extern std::filesystem::path shellLayoutPath();

	[[nodiscard]] extern Result<ShellLayout, engine::diag::Diagnostic> readShellLayout(
		ref<const std::filesystem::path> path_
	);

	[[nodiscard]] extern Result<void, engine::diag::Diagnostic> writeShellLayout(
		ref<const std::filesystem::path> path_,
		ref<const ShellLayout> layout_
	);

	/**
	 * Missing file: empty, silent. Newer version: renamed to `<name>.v<N>.bak`.
	 * Unreadable, older or invalid: renamed to `<name>.bad.bak`. Both post a warning and give an empty layout.
	 */
	[[nodiscard]] extern ShellLayout loadOrEmpty(
		ref<const std::filesystem::path> path_,
		ref<engine::reflow::uikit::NotificationCenter> notices_
	);
}
