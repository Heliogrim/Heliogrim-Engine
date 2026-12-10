#include "ConfigInit.hpp"

import Editor.Boot;
import Engine.Common;
import Engine.Config;
import Engine.Storage;
import Engine.Storage.Registry;

using namespace hg;

void editor::boot::initStorage(cref<engine::Config> cfg_, ref<engine::StorageModule> module_) {

	auto lfsOwned = make_uptr<engine::storage::system::LocalFileSystemProvider>();
	auto lfs = lfsOwned.get();

	/**/

	auto& registry = *module_.getRegistry();
	registry.addProvider(std::move(lfsOwned));

	/**/

	{
		auto cachePath = cfg_.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalCachePath);
		::hg::assertrt(cachePath.has_value() && cachePath.value().has_value());

		registry.addRepository(
			lfs->makeCacheRepository(editor::boot::requireConfigPath(cachePath->value(), "ProjectConfigProperty::eLocalCachePath"sv))
		);
	}

	/**/

	{
		auto projectPath = cfg_.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalBasePath);
		::hg::assertrt(projectPath.has_value() && projectPath.value().has_value());

		registry.addRepository(
			lfs->makeProjectRepository(editor::boot::requireConfigPath(projectPath->value(), "ProjectConfigProperty::eLocalBasePath"sv))
		);
	}

	/**/

	{
		auto cachePath = cfg_.getTyped<Utf8String>(engine::cfg::EditorConfigProperty::eLocalCachePath);
		::hg::assertrt(cachePath.has_value() && cachePath.value().has_value());

		registry.addRepository(
			lfs->makeCacheRepository(editor::boot::requireConfigPath(cachePath->value(), "EditorConfigProperty::eLocalCachePath"sv))
		);
	}

	/**/

	{
		auto editorPath = cfg_.getTyped<Utf8String>(engine::cfg::EditorConfigProperty::eLocalEditorPath);
		::hg::assertrt(editorPath.has_value() && editorPath.value().has_value());

		registry.addRepository(
			lfs->makeEditorRepository(editor::boot::requireConfigPath(editorPath->value(), "EditorConfigProperty::eLocalEditorPath"sv))
		);
	}
}
