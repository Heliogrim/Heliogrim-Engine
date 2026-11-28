#include "pch.h"

/**/

import Editor.Boot;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Common.Math;
import Engine.Graphics.Types;
import Engine.Logging;

using namespace hg;
using namespace hg::engine::assets;
using namespace hg::engine::assets::system;
using namespace hg::engine;

namespace EditorBoot {
	namespace {
		[[nodiscard]] Arci<Asset> makeAsset(const AssetGuid guid_) {
			auto concrete = Arci<TextureAsset>::create(
				AssetGuid { guid_ },
				StringView { "boot-save" },
				AssetReferenceUrl { engine::storage::ArchiveUrl {} },
				AssetUrl { AssetPath { "test" }, AssetName { "boot-save" } },
				AssetGuid {},
				Vector<AssetGuid> {},
				math::uivec3 { 1u, 1u, 1u },
				graphics::TextureFormat::eR8G8B8A8Unorm,
				1u,
				graphics::TextureType::e2d
			);
			return concrete->arci_from_this<Asset>();
		}

		struct BootSaveFixture :
			public ::testing::Test {
			AssetRegistry registry {};

			void SetUp() override {
				Logger::setup();
				registry.setup();
			}

			void TearDown() override { Logger::destroy(); }
		};
	}

	TEST_F(BootSaveFixture, SavedAssetIsRegistered) {
		const auto guid = generate_asset_guid();
		bool saved = false;

		EXPECT_TRUE(editor::boot::registerThenSave(registry, makeAsset(guid), [&] { return saved = true; }));

		EXPECT_TRUE(saved);
		EXPECT_TRUE(registry.hasAsset(guid));
	}

	TEST_F(BootSaveFixture, FailedSaveUnregistersAsset) {
		const auto guid = generate_asset_guid();

		EXPECT_FALSE(editor::boot::registerThenSave(registry, makeAsset(guid), [] { return false; }));

		EXPECT_FALSE(registry.hasAsset(guid));
	}

	TEST_F(BootSaveFixture, TakenGuidSkipsSave) {
		const auto guid = generate_asset_guid();
		ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(guid) }));
		bool saved = false;

		EXPECT_FALSE(editor::boot::registerThenSave(registry, makeAsset(guid), [&] { return saved = true; }));

		EXPECT_FALSE(saved);
		EXPECT_TRUE(registry.hasAsset(guid));
	}
}
