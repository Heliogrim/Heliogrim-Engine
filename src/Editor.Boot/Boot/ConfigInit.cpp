#include <Engine.Common/__macro.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Editor.Boot;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Config;
import Engine.Graphics.Render.Passes;
import Engine.Logging;
import Engine.Scheduler;

using namespace hg;

/**/

[[nodiscard]] static std::filesystem::path getProjectAssetPath();

[[nodiscard]] static std::filesystem::path getProjectCachePath();

[[nodiscard]] static std::filesystem::path getProjectRootPath();

[[nodiscard]] static std::filesystem::path getEditorAssetPath();

[[nodiscard]] static std::filesystem::path getEditorInstallPath();

[[nodiscard]] static std::filesystem::path getEditorUserCachePath();

[[nodiscard]] static std::filesystem::path getProcessModulePath();

/**/

template <typename Key_, typename Provider_>
static void initPath(
	ref<engine::Config> cfg_,
	const Key_ key_,
	ref<const std::filesystem::path> path_,
	const Provider_ provider_,
	const StringView keyName_
) {
	std::ignore = cfg_.init(key_, editor::boot::requireConfigUtf8(path_, keyName_), provider_);
}

/**/

void editor::boot::initProjectConfig(ref<engine::Config> cfg_, ref<engine::cfg::ProjectProvider> provider_) {

	/**/

	{
		auto projectPath = getProjectRootPath();
		initPath(
			cfg_,
			engine::cfg::ProjectConfigProperty::eLocalBasePath,
			projectPath,
			engine::cfg::query_provider_id(provider_),
			"ProjectConfigProperty::eLocalBasePath"sv
		);
	}

	/**/

	{
		auto projectAssetPath = getProjectAssetPath();
		initPath(
			cfg_,
			engine::cfg::ProjectConfigProperty::eLocalAssetPath,
			projectAssetPath,
			engine::cfg::query_provider_id(provider_),
			"ProjectConfigProperty::eLocalAssetPath"sv
		);
	}

	/**/

	{
		auto projectCachePath = getProjectCachePath();
		initPath(
			cfg_,
			engine::cfg::ProjectConfigProperty::eLocalCachePath,
			projectCachePath,
			query_provider_id(provider_),
			"ProjectConfigProperty::eLocalCachePath"sv
		);
	}

	/**/

	std::ignore = cfg_.init(
		engine::cfg::AudioConfigProperty::eStftSize,
		engine::audio::defaultAudioConfig.stftSize,
		query_provider_id(provider_)
	);

	constexpr auto lightGrid = engine::render::graph::LightGridConfig {};
	std::ignore = cfg_.init(
		engine::cfg::RenderConfigProperty::eMaxVisibleLights,
		lightGrid.maxVisibleLights,
		query_provider_id(provider_)
	);
	std::ignore = cfg_.init(
		engine::cfg::RenderConfigProperty::eLightDensity,
		lightGrid.density,
		query_provider_id(provider_)
	);

}

void editor::boot::initEditorConfig(ref<engine::Config> cfg_, ref<cfg::EditorProvider> provider_) {

	/**/

	{
		auto editorAssetPath = getEditorAssetPath();
		initPath(
			cfg_,
			engine::cfg::EditorConfigProperty::eLocalAssetPath,
			editorAssetPath,
			query_provider_id(provider_),
			"EditorConfigProperty::eLocalAssetPath"sv
		);
	}

	/**/

	{
		auto userCachePath = getEditorUserCachePath();
		initPath(
			cfg_,
			engine::cfg::EditorConfigProperty::eLocalCachePath,
			userCachePath,
			query_provider_id(provider_),
			"EditorConfigProperty::eLocalCachePath"sv
		);
	}

	/**/

	{
		auto editorPath = getEditorInstallPath();
		initPath(
			cfg_,
			engine::cfg::EditorConfigProperty::eLocalEditorPath,
			editorPath,
			query_provider_id(provider_),
			"EditorConfigProperty::eLocalEditorPath"sv
		);
	}

	/**/

	using scheduler_props = engine::cfg::SchedulerConfigProperty;
	const auto provider = query_provider_id(provider_);

	std::ignore = cfg_.init(scheduler_props::eWorkerCount, 0u, provider);
	std::ignore = cfg_.init(scheduler_props::eWorkerReserve, 0u, provider);

	constexpr engine::scheduler::LanePolicyConfig laneDefaults {};
	std::ignore = cfg_.init(scheduler_props::eLaneSlice, laneDefaults.sliceMicros, provider);
	std::ignore = cfg_.init(scheduler_props::eInteractiveFloor, laneDefaults.interactiveFloorMicros, provider);
	std::ignore = cfg_.init(scheduler_props::eBackgroundFloor, laneDefaults.backgroundFloorMicros, provider);
	std::ignore = cfg_.init(scheduler_props::eLaneReserve, laneDefaults.reserve, provider);
	std::ignore = cfg_.init(scheduler_props::eFrameWaitLimit, laneDefaults.frameWaitLimitMicros, provider);
	std::ignore = cfg_.init(scheduler_props::ePreferCacheGroup, laneDefaults.preferCacheGroup, provider);
	std::ignore = cfg_.init(scheduler_props::eCacheGroupMinWorkers, laneDefaults.cacheGroupMinWorkers, provider);
	std::ignore = cfg_.init(scheduler_props::eCacheGroupHelpWait, laneDefaults.cacheGroupHelpMicros, provider);

	std::ignore = cfg_.init(engine::cfg::PhysicsConfigProperty::eWidth, 0u, provider);

}

/**/

#if ENV_WIN

struct RegReadError {};

static tl::expected<std::filesystem::path, RegReadError> readPathFromReg(std::wstring_view keyPath_);

/**/

std::filesystem::path getProjectRootPath() {
	// Question: How should we determine the root path, as we need the installation path for the runtime installation or editor, or the project path for a project setup?
	const auto cwd = std::filesystem::current_path();
	return clone(cwd);
}

std::filesystem::path getProjectAssetPath() {
	return getProjectRootPath().append(R"(assets)");
}

std::filesystem::path getProjectCachePath() {
	return getProjectRootPath().append(R"(.cache)");
}

std::filesystem::path getEditorInstallPath() {
	return getProcessModulePath();
	//return getCommonInstallPath().value<>().append(R"(Heliogrim\Editor)");
}

std::filesystem::path getEditorAssetPath() {
	return getEditorInstallPath().append(R"(assets)");
}

std::filesystem::path getEditorUserCachePath() {
	auto common = readPathFromReg(
		L"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders\\Local AppData"
	);
	return common.map(
		[](std::filesystem::path& known_) {
			return known_.append(R"(Heliogrim)");
		}
	).value_or(getProjectRootPath()).append(R"(.cache)");
}

/**/

#include <Windows.h>
// Note: <Psapi.h> depends on <windows.h> header
#include <Psapi.h>

std::filesystem::path getProcessModulePath() {
	Array<_::byte, 256> tmpData {};
	auto length = GetModuleFileNameW(
		nullptr,
		std::bit_cast<wchar_t*>(tmpData.data()),
		static_cast<DWORD>(tmpData.size() / sizeof(wchar_t))
	);
	::hg::assertrt(GetLastError() != ERROR_INSUFFICIENT_BUFFER);
	return std::filesystem::path {
		std::wstring_view { std::bit_cast<wchar_t*>(tmpData.data()), length }
	}.parent_path();
}

[[nodiscard, maybe_unused]] static decltype(auto) getCommonInstallPath() {
	return readPathFromReg(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\ProgramFilesDir");
}

tl::expected<std::filesystem::path, RegReadError> readPathFromReg(std::wstring_view keyPath_) {

	constexpr auto checkPattern = std::wstring_view { L"HKEY_LOCAL_MACHINE" };
	const auto keyRootIdx = keyPath_.find(checkPattern);
	if (keyRootIdx == std::wstring::npos) {
		return tl::make_unexpected(RegReadError {});
	}

	/**/

	constexpr auto delimPattern = std::wstring_view { L"/" };
	const auto keyNameIdx = keyPath_.find_last_of(delimPattern);
	if (keyNameIdx == std::wstring::npos) {
		return tl::make_unexpected(RegReadError {});
	}

	/**/

	const auto keySubPath = keyPath_.substr(
		keyRootIdx + checkPattern.size(),
		keyNameIdx - (keyRootIdx + checkPattern.size())
	);
	const auto keyName = keySubPath.substr(keyNameIdx + 1uLL);

	/**/

	Array<_::byte, 256> tmpRegData {};
	DWORD tmpRegDataSize {};

	const auto result = RegGetValueW(
		HKEY_LOCAL_MACHINE,
		keySubPath.data(),
		keyName.data(),
		REG_SZ,
		nullptr,
		tmpRegData.data(),
		&tmpRegDataSize
	);

	/**/

	if (result != ERROR_SUCCESS) {
		return tl::make_unexpected(RegReadError {});
	}

	/**/

	const auto regDataView = std::wstring_view {
		std::bit_cast<wchar_t*>(tmpRegData.data()), tmpRegDataSize / sizeof(wchar_t)
	};
	return std::filesystem::path { regDataView };
}
#else

std::filesystem::path getProjectRootPath() {
	// Question: How should we determine the root path, as we need the installation path for the runtime installation or editor, or the project path for a project setup?
	const auto cwd = std::filesystem::current_path();
	return clone(cwd);
}

std::filesystem::path getProjectAssetPath() {
	return getProjectRootPath().append(R"(assets)");
}

std::filesystem::path getProjectCachePath() {
	return getProjectRootPath().append(R"(.cache)");
}

std::filesystem::path getEditorAssetPath() {
	return getEditorInstallPath().append(R"(assets)");
}

std::filesystem::path getEditorInstallPath() {
	return getProcessModulePath();
	//return getCommonInstallPath().value<>().append(R"(Heliogrim\Editor)");
}

std::filesystem::path getEditorUserCachePath() {
	return getProjectRootPath().append(R"(.cache)");
}

/**/

#include <libgen.h>
#include <string.h>
#include <unistd.h>

std::filesystem::path getProcessModulePath() {
	Array<_::byte, 256> tmpData {};

	s64 readSize = readlink(
		"/proc/self/exe",
		std::bit_cast<char*>(tmpData.data()),
		(tmpData.size() / sizeof(char)) - 1
	);
	if (readSize != -1) {
		tmpData[readSize] = std::bit_cast<_::byte>('\0');
		dirname(std::bit_cast<char*>(tmpData.data()));
		strcat(std::bit_cast<char*>(tmpData.data()), "/");
		return std::filesystem::path { std::string_view { std::bit_cast<char*>(tmpData.data()) } };
	}

	if (getcwd(std::bit_cast<char*>(tmpData.data()), tmpData.size() / sizeof(char)) == NULL) {
		return std::filesystem::path {};
	}

	strcat(std::bit_cast<char*>(tmpData.data()), "/");
	return std::filesystem::path { std::string_view { std::bit_cast<char*>(tmpData.data()) } };
}

#endif

/**/

engine::fs::Path editor::boot::requireConfigPath(const Utf8StringView text_, const StringView key_) {
	auto path = engine::fs::Path::fromUtf8(text_);
	if (not path.has_value()) {
		::hg::panic(std::format("Config path `{}` is not a valid path.", key_));
	}
	return ::hg::move(path).value();
}

Utf8String editor::boot::requireConfigUtf8(ref<const std::filesystem::path> path_, const StringView key_) {
	auto text = toUtf8(path_);
	if (not text.has_value()) {
		::hg::panic(std::format("Config path `{}` has no valid UTF-8 form.", key_));
	}
	return ::hg::move(text).value();
}
