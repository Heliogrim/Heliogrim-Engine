#include "UnknownImport.hpp"

#include <Engine.Common/__macro.hpp>

#if ENV_WIN
#include <Windows.h>
/**/
#include <ShObjIdl_core.h>
#endif

import Editor.Action;
import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Logging;
import Engine.Platform;

using namespace hg::editor::assets;
using namespace hg::engine::storage;
using namespace hg;

/**/

struct SelectFileFilter {
	string name;
	string pattern;
};

[[nodiscard]] static Future<FileUrl, std::runtime_error> requestPlatformSelect(mref<Vector<SelectFileFilter>> filter_);

[[nodiscard]] static std::wstring stringToWString(ref<const std::string> string_);

/**/

actions::UnknownImport::UnknownImport(mref<engine::storage::FileUrl> localFileSource_, mref<engine::storage::FileUrl> importPath_) :
	InheritMeta(),
	_localFileSource(::hg::move(localFileSource_)),
	_importPath(::hg::move(importPath_)) {}

actions::UnknownImport::~UnknownImport() = default;

bool actions::UnknownImport::isReversible() const noexcept {
	return false;
}

Result<void, std::runtime_error> actions::UnknownImport::apply() {

	setRunning();

	/**/

	if (_importPath.scheme() != FileScheme && _importPath.scheme() != FileProjectScheme) {
		IM_CORE_ERRORF(
			"Failed to import unknown data, cause the import destination schema (`{}`) is currently not support. Only `file` and `file+project` supported.",
			_importPath.scheme()
		);
		::hg::assertd(false);
		setFinished();
		return Unexpected { std::runtime_error { "Unsupported url schema for import destination." } };
	}

	auto destination = [](ref<const FileUrl> importPath_) -> Opt<engine::res::ImportDestination> {

		const auto& cfg = engine::Engine::getEngine()->getConfig();
		const auto& projectPath = cfg.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalAssetPath);

		::hg::assertrt(projectPath.has_value() && projectPath->has_value());

		auto projectRoot = engine::fs::Path::fromUtf8(**projectPath);
		if (not projectRoot.has_value()) {
			IM_CORE_ERRORF("Config path `ProjectConfigProperty::eLocalAssetPath` is not a valid path.");
			return None;
		}

		const auto projectParent = engine::fs::normalized_path_from(projectRoot.value());
		::hg::assertrt(importPath_.path().equals(projectParent) || importPath_.path().isSubPathOf(projectParent));

		const auto relative = ::std::filesystem::relative(importPath_.path(), projectParent);
		return SomeVal<engine::res::ImportDestination>(
			engine::res::ImportDestination { .virtualBasePath = engine::fs::Path { relative }, .virtualRemapScheme = FileProjectScheme }
		);
	}(_importPath);

	/**/

	if (not destination.has_value()) {
		setFinished();
		return Unexpected { std::runtime_error { "Project asset path is not a valid path." } };
	}

	if (not std::filesystem::exists(_importPath.path())) {
		std::filesystem::create_directories(_importPath.path());
	}

	if (not std::filesystem::is_directory(_importPath.path())) {
		setFinished();
		return Unexpected { std::runtime_error { "Import path is not a directory." } };
	}

	auto importFile = FileUrl {
		clone(FileScheme), engine::fs::Path {
			_importPath.path() /
			static_cast<ref<const std::filesystem::path>>(_localFileSource.path()).filename()
		}
	};

	// TODO: Issue warning when we already have data at the importFile location.
	// TODO:	Add option to change the import file name and directory.

	if (not std::filesystem::copy_file(_localFileSource.path(), importFile.path(), std::filesystem::copy_options::none)) {
		setFinished();
		// Error: Will "throw" when used with double- or re-import operation
		// TODO: Check for process lock, open file, or any indexer blocking the copy'or'update filesystem operation.
		return Unexpected { std::runtime_error { "Failed to copy file to import directory." } };
	}

	/**/

	// Follow-up action with its own log entry; nesting apply inside this body would deadlock under claims.
	applyDeferred(Arci<AutoImportAction>::create(::hg::move(importFile), ::hg::move(destination).value()).into<Action>());
	setFinished();

	return Expected<void> {};
}

Result<void, std::runtime_error> actions::UnknownImport::revoke() {
	::hg::todo_panic();
}

Result<void, std::runtime_error> actions::UnknownImport::undo() {
	::hg::todo_panic();
}

/**/

Result<Arci<actions::UnknownImport>, std::runtime_error> actions::makeUnknownWithExplorer(mref<engine::storage::FileUrl> importPath_) {

	if (importPath_.path().empty()) {
		const auto& cfg = engine::Engine::getEngine()->getConfig();
		const auto& projectPath = cfg.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalAssetPath);
		::hg::assertrt(projectPath.has_value() && projectPath->has_value());
		auto projectRoot = engine::fs::Path::fromUtf8(**projectPath);
		if (not projectRoot.has_value()) {
			IM_CORE_ERRORF("Config path `ProjectConfigProperty::eLocalAssetPath` is not a valid path.");
			return Unexpected { std::runtime_error { "Project asset path is not a valid path." } };
		}

		importPath_ = FileUrl { clone(FileScheme), ::hg::move(projectRoot).value() };
	}

	auto result = await(
		requestPlatformSelect(
			{
				{ "EXR", "*.exr" },
				{ "FBX", "*.fbx" },
				{ "FLAC", "*.flac" },
				{ "JPEG", "*.jpg;*.jpeg" },
				{ "KTX", "*.ktx;*.ktx2" },
				{ "OBJ Model", "*.obj" },
				{ "OGG", "*.ogg" },
				{ "PNG", "*.png" },
				{ "True-Type Font", "*.ttf" },
				{ "Vorbis", "*.vorbis" },
				{ "Wave Audio", "*.wav" }
			}
		)
	);
	if (not result.has_value()) {
		if (result.error().is<std::runtime_error>()) {
			return Unexpected { std::move(result.error().as<std::runtime_error>()) };
		}
		// Broken: the platform queue dropped the request, treat it as a cancelled selection.
		return Unexpected { std::runtime_error { "File selection was cancelled." } };
	}
	return Arci<actions::UnknownImport>::create(::hg::move(result).value(), ::hg::move(importPath_));
}

/**/

#if ENV_WIN

Future<FileUrl, std::runtime_error> requestPlatformSelect(mref<Vector<SelectFileFilter>> filter_) {

	auto select = [](ref<const Vector<SelectFileFilter>> filters) -> Result<FileUrl, std::runtime_error> {

		::IFileOpenDialog* winFileDialog = nullptr;
		auto result = ::CoCreateInstance(
			::CLSID_FileOpenDialog,
			nullptr,
			CLSCTX_ALL,
			::IID_IFileOpenDialog,
			reinterpret_cast<void**>(&winFileDialog)
		);
		if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS)) {
			return Unexpected { std::runtime_error { "Failed to instantiate file dialog." } };
		}

		auto dialog = UniquePtr<::IFileOpenDialog, void(*)(::IFileOpenDialog*)> {
			std::exchange(winFileDialog, nullptr), [](::IFileOpenDialog* obj_) { obj_->Release(); }
		};

		/**/

		auto filterStrings = Vector<std::wstring> {};
		filterStrings.resize((filters.size() + 1uLL) * 2uLL);
		auto filter = Vector<::COMDLG_FILTERSPEC> {};
		filter.resize(filters.size() + 1uLL);

		for (auto idx = 0uL; idx < filters.size(); ++idx) {

			filterStrings[idx * 2] = stringToWString(filters[idx].name);
			filter[idx].pszName = filterStrings[idx * 2].c_str();

			filterStrings[idx * 2 + 1] = stringToWString(filters[idx].pattern);
			filter[idx].pszSpec = filterStrings[idx * 2 + 1].c_str();
		}

		filterStrings[filters.size() * 2] = L"All Files";
		filter[filters.size()].pszName = filterStrings[filters.size() * 2].c_str();

		filterStrings[filters.size() * 2 + 1uLL] = L"*.*";
		filter[filters.size()].pszSpec = filterStrings[filters.size() * 2 + 1uLL].c_str();

		result = dialog->SetFileTypes(static_cast<u32>(filter.size()), filter.data());

		if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS)) {
			return Unexpected { std::runtime_error { "Failed to set file type filters." } };
		}

		/**/

		result = dialog->Show(nullptr);

		if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
			return Unexpected { std::runtime_error { "File dialog was canceled." } };
		} else if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS)) {
			return Unexpected { std::runtime_error { "Failed to open configured file dialog." } };
		}

		/**/

		::IShellItem* reportItem = nullptr;
		result = dialog->GetResult(&reportItem);

		if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS)) {
			return Unexpected { std::runtime_error { "Failed to get shell item from file dialog." } };
		}

		auto item = UniquePtr<::IShellItem, void(*)(::IShellItem*)> {
			std::exchange(reportItem, nullptr), [](::IShellItem* obj_) { obj_->Release(); }
		};

		/**/

		wchar_t* reportPath = nullptr;
		result = item->GetDisplayName(::SIGDN_FILESYSPATH, &reportPath);

		if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS)) {
			return Unexpected { std::runtime_error { "Failed to get file path from shell item." } };
		}

		/**/

		auto standard = std::filesystem::path { reportPath };
		auto report = FileUrl { clone(FileScheme), engine::fs::Path { ::hg::move(standard) } };

		return Expected(::hg::move(report));
	};

	/**/

	const auto engine = engine::Engine::getEngine();
	auto platform = engine::Platform::get();

	// A closed platform inbox surfaces as Broken, which the caller treats as a cancelled selection.
	return platform->platformThread().post([filters = ::hg::move(filter_), select] { return select(filters); }).then(
		[](Result<FileUrl, std::runtime_error>&& result_) { return ::hg::move(result_); }
	);
}

std::wstring stringToWString(ref<const std::string> string_) {
	auto result = std::wstring {};
	result.resize(string_.size());

	auto size = std::size_t {};
	::mbstowcs_s(&size, result.data(), result.size() + 1uLL, string_.c_str(), string_.size());
	return result;
}

#endif
