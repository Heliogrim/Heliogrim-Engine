#include "pch.h"

/**/

#include <Engine.Assets.Type/AssetLoad.hpp>
#include <Engine.Common/__macro.hpp>

#include "../Editor.Action/Action/Import/AutoImportAction.hpp"
#include "../Editor.Boot/Boot/SerializationInit.hpp"
#include "../Editor.Boot/Boot/UniverseInit.hpp"

import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Config;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Logging;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Engine.Storage.System;

using namespace hg;
using namespace hg::engine::serialization;
using namespace hg::engine::resource;

namespace hg::test {
	// The editor does not derive from GameEngine; its serialization init must register the source revisions itself.
	TEST(EditorUtf8Persistence, SerializationInitRegistersSourceRevisions) {
		engine::Config config {};
		engine::SerializationModule module {};
		editor::boot::initSerialization(config, module);

		for (const auto type : {
			engine::assets::FontAsset::typeId,
			engine::assets::ImageAsset::typeId,
			engine::assets::StaticGeometry::typeId
		}) {
			auto archive = BufferArchive {};
			{
				auto structured = StructuredArchive { archive };
				auto record = structured.insertRootSlot().intoStruct();
				module.migrations().writeRevision(record, type);
			}
			archive.seek(0);
			auto structured = StructuredArchive { archive };
			EXPECT_EQ(structured.getRootSlot().asStruct().revision(), 1u);
		}
	}

	#ifdef _WIN32
	// A lone surrogate is a legal Windows path, but has no UTF-8 form.
	static engine::fs::Path unencodablePath() {
		return engine::fs::Path { std::wstring { L"a\xD800.ttf" } };
	}

	// Engine/storage modules are not booted here: any attempt to reach them past the pre-check would crash.
	struct WantedSave : ::testing::Test {
		void SetUp() override { Logger::setup(); }
		void TearDown() override { Logger::destroy(); }
	};

	TEST_F(WantedSave, RefusesUnencodableLevelData) {
		engine::assets::LevelAsset asset {};
		asset.setLevelData(engine::assets::AssetReferenceUrl { engine::storage::FileUrl { "file"sv, unencodablePath() } });
		const engine::core::Level level { asset };

		EXPECT_FALSE(editor::boot::wantedSave(level, asset));
	}

	TEST(EditorUtf8Persistence, AutoStoreSkipsUnencodableSourceWithoutWriting) {
		Vector<engine::fs::Url> urls {};
		urls.push_back(engine::fs::Url { "file"sv, unencodablePath() });
		Vector<Arci<engine::assets::Asset>> assets {};
		assets.push_back(
			Arci<engine::assets::FontAsset>::create(
				AssetGuid {}, "font"sv, engine::assets::AssetReferenceUrl {}, engine::assets::AssetUrl {}, ::hg::move(urls)
			).into<engine::assets::Asset>()
		);

		const auto base = std::filesystem::temp_directory_path() / L"utf8_autostore_probe";
		const engine::storage::FileUrl baseUrl { "file"sv, engine::fs::Path { std::wstring { base.wstring() } } };
		engine::diag::CollectingSink sink {};

		const auto stored = editor::autoStoreAssets(baseUrl, assets, sink);

		ASSERT_FALSE(stored.has_value());
		EXPECT_EQ(stored.error().front().code()->key, "save-refused");
		ASSERT_FALSE(sink.items().empty());
		EXPECT_EQ(sink.items().front().code()->key, "save-refused");
		EXPECT_FALSE(std::filesystem::exists(std::filesystem::path { base }.concat(L".imp")));
	}
	#endif
}
