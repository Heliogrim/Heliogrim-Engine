#include "pch.h"

/**/

import Editor.Import;
import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Resource.Archive;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportApplyFix {
	namespace {
		String codeOf(ref<const engine::diag::Diagnostic> d_) {
			return engine::diag::formatCode(d_.code()->code);
		}

		ImportRecord recordWithBare() {
			auto record = ImportRecord {};
			record.source.path = fs::Path { "a/b.gltf" };
			record.partMap.insert_or_assign("mesh:/Bare", PartEntry { generate_asset_guid(), AssetTypeId { 1uLL }, false });
			return record;
		}

		/** The fix Validate emits for a primitive without material. */
		engine::diag::Fix missingMaterialFix(const AssetGuid guid_) {
			auto at = engine::diag::AssetPath { "a/b.gltf", "overrides/mesh:/Bare/material" };
			auto edits = Vector<engine::diag::RecordEdit> {};
			edits.push_back({ at, encodeGuid4228(guid_) });
			return { "assign the default material", {}, engine::diag::Applicability::eMachineApplicable, std::move(edits) };
		}
	}

	TEST(ApplyFix, AssignsGuidAndSurvivesRoundTrip) {
		const auto guid = AssetGuid { 1u, 2u, 3u, 4u };
		auto record = recordWithBare();
		ASSERT_TRUE(applyFix(record, missingMaterialFix(guid)).has_value());
		const auto* held = std::get_if<AssetGuid>(&record.overrides["mesh:/Bare"]["material"]);
		ASSERT_NE(held, nullptr);
		EXPECT_EQ(*held, guid);

		auto written = writeRecord(record);
		ASSERT_TRUE(written.has_value());
		written->seek(0);
		auto read = readRecord(written.value());
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read.value(), record);
	}

	TEST(ApplyFix, NonAsciiSourceAppliesItsOwnFix) {
		const auto name = String { reinterpret_cast<const char*>(u8"\u00e9.gltf") };
		auto record = ImportRecord {};
		record.source.path = fs::Path { std::filesystem::path { u8"\u00e9.gltf" }.native() };
		record.partMap.insert_or_assign("mesh:/Bare", PartEntry { generate_asset_guid(), AssetTypeId { 1uLL }, false });
		auto edits = Vector<engine::diag::RecordEdit> {};
		edits.push_back({
			engine::diag::AssetPath { name, "overrides/mesh:/Bare/material" },
			encodeGuid4228(AssetGuid { 1u, 2u, 3u, 4u })
		});
		const auto fix = engine::diag::Fix {
			"assign the default material",
			{},
			engine::diag::Applicability::eMachineApplicable,
			std::move(edits)
		};
		EXPECT_TRUE(applyFix(record, fix).has_value());
	}

	TEST(ApplyFix, ReadOnlyRefused) {
		auto record = recordWithBare();
		record.readOnly = true;
		const auto result = applyFix(record, missingMaterialFix(AssetGuid { 1u, 2u, 3u, 4u }));
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(codeOf(result.error()), "IMP0014");
		EXPECT_TRUE(record.overrides.empty());
	}

	TEST(ApplyFix, UnknownPathRefusedAndNothingWritten) {
		auto record = recordWithBare();
		auto fix = missingMaterialFix(AssetGuid { 1u, 2u, 3u, 4u });
		fix.recordEdits.push_back({ { "a/b.gltf", "overrides/mesh:/Nope/material" }, "x" });
		const auto result = applyFix(record, fix);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(codeOf(result.error()), "IMP0016");
		EXPECT_TRUE(record.overrides.empty());

		fix.recordEdits.pop_back();
		fix.recordEdits.front().at.url = "other.gltf";
		EXPECT_EQ(codeOf(applyFix(record, fix).error()), "IMP0016");
	}

	TEST(ApplyFix, TextOnlyFixNotApplicable) {
		auto record = recordWithBare();
		const auto fix = engine::diag::Fix { "t", {}, engine::diag::Applicability::eMaybeIncorrect, {} };
		const auto result = applyFix(record, fix);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(codeOf(result.error()), "IMP0006");
		EXPECT_TRUE(record.overrides.empty());
	}

	TEST(ApplyFix, BackslashSourceMatchesGenericUrl) {
		auto record = recordWithBare();
		record.source.path = fs::Path { "a\\b.gltf" };
		EXPECT_TRUE(applyFix(record, missingMaterialFix(AssetGuid { 1u, 2u, 3u, 4u })).has_value());
	}

	TEST(ApplyFix, GuidKeyWithBadValueRefusedOtherKeysStayStrings) {
		auto record = recordWithBare();
		auto fix = engine::diag::Fix { "t", {}, engine::diag::Applicability::eMaybeIncorrect, {} };
		fix.recordEdits.push_back({ { "a/b.gltf", "overrides/mesh:/Bare/name" }, "2-sided" });
		ASSERT_TRUE(applyFix(record, fix).has_value());
		EXPECT_EQ(std::get<String>(record.overrides["mesh:/Bare"]["name"]), "2-sided");

		fix.recordEdits.push_back({ { "a/b.gltf", "overrides/mesh:/Bare/material" }, "12" });
		const auto result = applyFix(record, fix);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(codeOf(result.error()), "IMP0006");
		EXPECT_FALSE(record.overrides["mesh:/Bare"].contains("material"));
	}
}
