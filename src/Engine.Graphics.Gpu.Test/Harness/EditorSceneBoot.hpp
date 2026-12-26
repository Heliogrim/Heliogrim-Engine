#pragma once

// shortcut: temporary editor-scene test (owner ruling 2026-12-03), moves to the S61 scene-fixture suite (#141)

#include <Editor.Action/ActionManager.hpp>
#include <Editor.Boot/Boot/ActorInit.hpp>
#include <Editor.Boot/Boot/AssetInit.hpp>
#include <Editor.Boot/Boot/SerializationInit.hpp>
#include <Editor.Boot/Boot/StorageInit.hpp>
#include <Engine.Common/String/Utf8String.hpp>

#include "SceneGpu.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)

import Engine.ACS;
import Engine.Accel;
import Engine.Assets;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.IO;
import Engine.Graphics.Loader;
import Engine.Resource;
import Engine.Storage;
import std;
#endif

namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;

	// shortcut: the tests destroy these views so TearDown validates clean, drop once Resource<T> owns its value (#352)
	inline void releaseSparseViews(const std::span<const Arc<graphics::MaterialResource>> materials_, const vk::Device vkDevice_) {
		for (const auto& material : materials_) {
			const auto materialGuard = material->acquire(resource::ResourceUsageFlag::eRead);
			const auto slots = materialGuard.imm()->getParameters().size();
			for (auto slot = 0uz; slot < slots; ++slot) {
				const auto& texture = materialGuard.imm()->getParam<smr<graphics::TextureResource>>(graphics::material::ParameterIdentifier { static_cast<u16>(slot) });
				if (texture == nullptr) {
					continue;
				}

				const auto guard = texture->acquire(resource::ResourceUsageFlag::eRead);
				auto* const sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
				if (sparse != nullptr) {
					if (const auto view = sparse->vkImageView(nullptr, nullptr); view != nullptr) {
						vkDevice_.destroyImageView(vk::ImageView { reinterpret_cast<VkImageView>(view) });
					}
				}
			}
		}
	}

	/**
	 * @details Boots the editor's module set (resources, serialization, storage, assets, actions, accel) on top of the
	 *  headless graphics engine, so the editor default assets load through the real loader chain.
	 */
	class EditorSceneBoot :
		public SceneGpu {
	protected:
		uptr<ResourceManager> _resources;
		SerializationModule _serialization;
		uptr<StorageModule> _storage;
		uptr<ActorModule> _actors;
		uptr<Assets> _assets;

		uptr<graphics::cache::GlobalCacheCtrl> _cacheCtrl;
		uptr<graphics::pool::GlobalResourcePool> _pool;

		std::filesystem::path _tempRoot;

		void SetUp() override {
			SceneGpu::SetUp();

			auto& engine = *Engine::getEngine();
			auto& config = engine.getConfig();
			auto& modules = engine.getModules();

			_tempRoot = std::filesystem::temp_directory_path() / "hg-editor-scene-boot" / u8"sc\u00E8ne";
			std::filesystem::create_directories(_tempRoot);

			/* Config: editor assets are the repository assets, the project is a temp dir without assets. */
			auto& editorProvider = config.registerProvider(make_uptr<editor::cfg::EditorProvider>());
			auto& projectProvider = config.registerProvider(make_uptr<engine::cfg::ProjectProvider>());
			const auto editorId = engine::cfg::query_provider_id(editorProvider);
			const auto projectId = engine::cfg::query_provider_id(projectProvider);

			const auto cache = toUtf8(_tempRoot / ".cache").value();
			const auto projectAssets = toUtf8(_tempRoot / "project-assets").value();
			std::ignore = config.init(
				engine::cfg::EditorConfigProperty::eLocalAssetPath,
				fromByteString(String { HG_TEST_ASSET_ROOT }).value(),
				editorId
			);
			std::ignore = config.init(engine::cfg::EditorConfigProperty::eLocalCachePath, cache, editorId);
			std::ignore = config.init(engine::cfg::EditorConfigProperty::eLocalEditorPath, toUtf8(_tempRoot).value(), editorId);
			std::ignore = config.init(engine::cfg::ProjectConfigProperty::eLocalBasePath, toUtf8(_tempRoot).value(), projectId);
			std::ignore = config.init(engine::cfg::ProjectConfigProperty::eLocalAssetPath, projectAssets, projectId);
			std::ignore = config.init(engine::cfg::ProjectConfigProperty::eLocalCachePath, cache, projectId);

			/* Modules */
			_resources = make_uptr<ResourceManager>();
			_storage = make_uptr<StorageModule>(engine);
			modules.addRootModule(*_resources);
			modules.addRootModule(_serialization);
			modules.addRootModule(*_storage);

			_actors = make_uptr<ActorModule>(engine);
			_assets = make_uptr<Assets>(engine);
			modules.addCoreModule(*_actors, core::ActorDepKey);
			modules.addCoreModule(*_assets, core::AssetsDepKey);

			auto result = modules.addSubModule(make_uptr<engine::Accel>(std::addressof(engine)));
			ASSERT_EQ(result, core::DependencyValidationResult::eSuccess);
			result = modules.addSubModule(make_uptr<editor::ActionManager>(engine));
			ASSERT_EQ(result, core::DependencyValidationResult::eSuccess);

			/* Setup, in the editor's order; core and sub modules want a fiber. */
			_storage->setup(config);
			_resources->setup();
			editor::boot::initSerialization(config, _serialization);
			editor::boot::initStorage(config, *_storage);

			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					_actors->setup();
					_assets->setup();
					for (const auto& subModule : modules.getSubModules()) {
						subModule->setup();
					}
					editor::boot::initActorClasses(*_actors);
					++done;
				}
			);
			ASSERT_TRUE(eventually(done, 1uL));

			/* Graphics loader chain with its own caches (the Graphics module keeps them private). */
			auto& graphics = *Graphics::get();
			auto sharedDevice = device();
			_cacheCtrl = make_uptr<graphics::cache::GlobalCacheCtrl>(make_uptr<graphics::cache::GlobalResourceCache>(sharedDevice));
			_pool = make_uptr<graphics::pool::GlobalResourcePool>(sharedDevice);
			_pool->setup();
			graphics::loader::register_loader(_resources->loader(), graphics, *_cacheCtrl, *_pool);
			graphics::loader::register_importer(_resources->importer(), graphics);

			/* Index the editor assets and register the code-defined defaults. */
			onFiber(
				[&] {
					editor::boot::initDefaultAssets();
					editor::boot::initAssets();
					++done;
				}
			);
			ASSERT_TRUE(eventually(done, 2uL));
		}

		void TearDown() override {
			auto& engine = *Engine::getEngine();
			auto& modules = engine.getModules();
			auto& graphics = *Graphics::get();

			if (_pool && _cacheCtrl && _resources) {
				graphics::loader::unregister_importer(_resources->importer(), graphics);
				graphics::loader::unregister_loader(_resources->loader(), graphics, *_cacheCtrl, *_pool);
				// Cached resources own views of the pool's atlases: every view must die before the pool is destroyed
				_cacheCtrl.reset();
				// Retired values destroy Vulkan objects: free them while the device is alive and before the loader chain goes away
				device()->vkDevice().waitIdle();
				device()->graphicsQueue()->retire()->drain();
				_pool->destroy();
			}
			_pool.reset();
			_cacheCtrl.reset();

			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					for (const auto& subModule : modules.getSubModules()) {
						subModule->destroy();
					}
					if (_assets) {
						_assets->destroy();
					}
					++done;
				}
			);
			std::ignore = eventually(done, 1uL);

			// core modules may only leave once no submodule is registered
			while (not modules.getSubModules().empty()) {
				std::ignore = modules.removeSubModule(modules.getSubModules().back().get());
			}

			if (_assets) {
				modules.removeCoreModule(*_assets);
			}
			if (_actors) {
				modules.removeCoreModule(*_actors);
			}
			// Root modules cannot leave while the Graphics core module is registered; ~Modules retracts them with the engine
			SceneGpu::TearDown();

			if (_resources) {
				_resources->destroy();
			}
			_assets.reset();
			_actors.reset();
			_storage.reset();
			_resources.reset();

			std::error_code ec;
			std::filesystem::remove_all(_tempRoot, ec);
		}
	};
}
