#include <Engine.Common/__macro.hpp>

#include "ConfigInit.hpp"

import Editor.Boot;
import Engine.Common;
import Engine.Config;

using namespace hg;

/**/

[[nodiscard]] static std::filesystem::path getRuntimeRootPath();

[[nodiscard, maybe_unused]] static std::filesystem::path getRuntimeCachePath();

/**/

void editor::boot::initRuntimeConfig(
	cref<EditorEngine> engine_,
	ref<engine::Config> cfg_,
	ref<engine::cfg::RuntimeProvider> provider_
) {

	/**/

	{
		auto runtimePath = getRuntimeRootPath();
		std::ignore = cfg_.init(
			engine::cfg::RuntimeConfigProperty::eLocalBasePath,
			requireConfigUtf8(runtimePath, "RuntimeConfigProperty::eLocalBasePath"sv),
			engine::cfg::query_provider_id(provider_)
		);
	}

}

/**/

std::filesystem::path getRuntimeRootPath() {
	// Question: How should we determine the root path, as we need the installation path for the runtime installation or editor, or the project path for a project setup?
	const auto cwd = std::filesystem::current_path();
	return clone(cwd);
}

std::filesystem::path getRuntimeCachePath() {
	return getRuntimeRootPath().append(R"(.cache)");
}
