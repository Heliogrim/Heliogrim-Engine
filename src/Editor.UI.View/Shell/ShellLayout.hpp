#pragma once

#include "ProjectShellState.hpp"
#include "WindowRecord.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	inline constexpr StringView mainWindowId = "main";

	struct ShellLayout {
		constexpr static u32 formatVersion = 1;

		Vector<WindowRecord> geometry;
		/** key = projectIdOf(root) */
		DenseMap<String, ProjectShellState> projects;
		/** Secondary window ids are "w<N>", never reused across projects */
		u64 nextWindowId = 1;
	};

	[[nodiscard]] extern String projectIdOf(ref<const std::filesystem::path> projectRoot_);

	/** UTF-8 bytes of a path string; `path::string()` throws on MSVC for paths outside the ANSI code page. */
	[[nodiscard]] extern String utf8Text(ref<const std::u8string> text_);
}
