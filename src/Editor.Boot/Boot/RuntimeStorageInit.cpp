#include "ConfigInit.hpp"

import Editor.Boot;
import Engine.Common;
import Engine.Config;
import Engine.Storage;
import Engine.Storage.Registry;

using namespace hg;

void editor::boot::initRuntimeStorage(cref<engine::Config> cfg_, ref<engine::StorageModule> module_) {

	// Problem: We need to retrieve the previous created lfs provider from the Engine::init storage function
	auto lfsOwned = make_uptr<engine::storage::system::LocalFileSystemProvider>();
	auto lfs = lfsOwned.get();

	/**/

	auto& registry = *module_.getRegistry();
	registry.addProvider(std::move(lfsOwned));

	/**/

	{
		auto cachePath = cfg_.getTyped<Utf8String>(engine::cfg::RuntimeConfigProperty::eLocalCachePath);
		::hg::assertrt(cachePath.has_value() && cachePath.value().has_value());

		registry.addRepository(
			lfs->makeCacheRepository(editor::boot::requireConfigPath(cachePath->value(), "RuntimeConfigProperty::eLocalCachePath"sv))
		);
	}

	/**/

	{
		auto runtimePath = cfg_.getTyped<Utf8String>(engine::cfg::RuntimeConfigProperty::eLocalBasePath);
		::hg::assertrt(runtimePath.has_value() && runtimePath.value().has_value());

		registry.addRepository(
			lfs->makeRuntimeRepository(editor::boot::requireConfigPath(runtimePath->value(), "RuntimeConfigProperty::eLocalBasePath"sv))
		);
	}
}
