#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Config;
import std;
#endif

namespace hg::editor {
	class EditorUI;
}

namespace hg::editor::ui {
	void initEditor(_In_ ref<EditorUI> editorUi_);

	/**
	 * Reads the project base path from the config, where it is stored as a utf-8 string.
	 *
	 * @returns The path, or none if the key is absent, of another type or not a valid path.
	 */
	[[nodiscard]] Opt<std::filesystem::path> readProjectBasePath(ref<const engine::Config> cfg_);
}
