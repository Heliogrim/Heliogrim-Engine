#include "pch.h"

/**/

import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics.Types;

using namespace hg;
using namespace hg::engine::assets;
using namespace hg::engine::assets::system;
using namespace hg::engine;

namespace AssetsUtils {
	namespace {
		[[nodiscard]] Arci<Asset> makeAsset(const AssetGuid guid_, const string_view name_) {
			auto concrete = Arci<TextureAsset>::create(
				AssetGuid { guid_ },
				StringView { name_ },
				AssetReferenceUrl { engine::storage::ArchiveUrl {} },
				AssetUrl { AssetPath { "test" }, AssetName { name_ } },
				AssetGuid {},
				Vector<AssetGuid> {},
				math::uivec3 { 1u, 1u, 1u },
				graphics::TextureFormat::eR8G8B8A8Unorm,
				1u,
				graphics::TextureType::e2d
			);
			return concrete->arci_from_this<Asset>();
		}

		struct InsertRenamedFixture :
			public ::testing::Test {
			AssetRegistry registry {};

			void SetUp() override { registry.setup(); }
		};
	}

	TEST_F(InsertRenamedFixture, LowestFreeSuffix) {
		ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(generate_asset_guid(), "Rock") }));
		ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(generate_asset_guid(), "Rock (2)") }));

		auto first = insertRenamed(registry, makeAsset(generate_asset_guid(), "Rock"));
		ASSERT_TRUE(first.has_value());
		EXPECT_EQ(first.value()->getAssetName(), "Rock (1)");

		auto second = insertRenamed(registry, makeAsset(generate_asset_guid(), "Rock"));
		ASSERT_TRUE(second.has_value());
		EXPECT_EQ(second.value()->getAssetName(), "Rock (3)");
	}

	TEST_F(InsertRenamedFixture, GuidCollisionNotRenamed) {
		const auto guid = generate_asset_guid();
		ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(guid, "Rock") }));

		auto res = insertRenamed(registry, makeAsset(guid, "Other"));

		ASSERT_FALSE(res.has_value());
		EXPECT_TRUE(res.error().is<IndexFailure>());
		EXPECT_EQ(registry.getAssetByGuid(guid)->getAssetName(), "Rock");
		Vector<nmpt<Asset>> textures {};
		registry.findAssetsByType(TextureAsset::typeId, textures);
		EXPECT_EQ(textures.size(), 1uLL);
	}

	TEST_F(InsertRenamedFixture, ExhaustedAttemptsReturnSoftFailure) {
		ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(generate_asset_guid(), "Rock") }));
		for (auto suffix = 1uLL; suffix < 1024uLL; ++suffix) {
			ASSERT_TRUE(registry.insert(AssetDescriptor { makeAsset(generate_asset_guid(), std::format("Rock ({})", suffix)) }));
		}

		const auto guid = generate_asset_guid();
		auto res = insertRenamed(registry, makeAsset(guid, "Rock"));

		ASSERT_FALSE(res.has_value());
		EXPECT_TRUE(res.error().is<IndexSoftFailure>());
		EXPECT_FALSE(registry.hasAsset(guid));
	}
}
