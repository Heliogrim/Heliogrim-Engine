#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Filesystem;
#endif

namespace hg::editor::boot {
	extern void initProjectConfig(_In_ ref<engine::Config> cfg_, _Inout_ ref<engine::cfg::ProjectProvider> provider_);

	extern void initEditorConfig(_In_ ref<engine::Config> cfg_, _Inout_ ref<cfg::EditorProvider> provider_);

	/* A configured path without a path or UTF-8 form leaves the process without a root; `key_` names the config key and the call panics. */
	[[nodiscard]] extern engine::fs::Path requireConfigPath(const Utf8StringView text_, const StringView key_);

	[[nodiscard]] extern Utf8String requireConfigUtf8(ref<const std::filesystem::path> path_, const StringView key_);
}
