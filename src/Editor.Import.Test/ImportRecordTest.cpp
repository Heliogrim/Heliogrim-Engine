#include "pch.h"

/**/

#include "../Editor.Import/Record/ImportRecord.Structured.hpp"

import Editor.Import;
import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Resource.Archive;
import Engine.Serialization;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ImportRecordTests {
	namespace {
		String codeOf(ref<const engine::diag::Diagnostic> d_) {
			return engine::diag::formatCode(d_.code()->code);
		}

		ImportRecord makeRecord() {
			auto record = ImportRecord {};
			record.source = FileStamp { fs::Path { "assets/a.gltf" }, 120uLL, 77LL, {} };
			record.source.hash.fill(0xABu);
			record.dependencies.push_back(FileStamp { fs::Path { "assets/a.bin" }, 9uLL, -5LL, {} });
			record.dependencies.back().hash[31] = 7u;
			record.translatorId = "gltf";
			record.translatorVersion = 3u;
			record.settings.values.insert_or_assign("flip", SettingValue { true });
			record.settings.values.insert_or_assign("scale", SettingValue { 1.5 });
			record.settings.values.insert_or_assign("count", SettingValue { s64 { -4 } });
			record.settings.values.insert_or_assign("axis", SettingValue { String { "y-up" } });
			const auto guid = generate_asset_guid();
			record.partMap.insert_or_assign("mesh:Body", PartEntry { guid, AssetTypeId { 11uLL }, false });
			record.partMap.insert_or_assign("mesh:#1", PartEntry { generate_asset_guid(), AssetTypeId { 12uLL }, true });
			record.partMap.insert_or_assign("image:Unused", PartEntry { .excluded = true });
			auto& ov = record.overrides["mesh:Body"];
			ov.insert_or_assign("slot:0", Override { generate_asset_guid() });
			ov.insert_or_assign("name", Override { String { "Hero" } });
			ov.insert_or_assign("type", Override { AssetTypeId { 5uLL } });
			ov.insert_or_assign("param:a", Override { std::in_place_index<3>, Variant<f32, math::vec3, math::vec4> { 0.5F } });
			ov.insert_or_assign("param:b", Override { std::in_place_index<3>, Variant<f32, math::vec3, math::vec4> { math::vec3 { 1.F, 2.F, 3.F } } });
			ov.insert_or_assign("param:c", Override { std::in_place_index<3>, Variant<f32, math::vec3, math::vec4> { math::vec4 { 1.F, 2.F, 3.F, 4.F } } });
			record.state = RecordState::eSourceMissing;
			record.importedAt = 1234567LL;
			return record;
		}
	}

	TEST(ImportRecord, RoundTrip) {
		const auto record = makeRecord();
		auto written = writeRecord(record);
		ASSERT_TRUE(written.has_value());
		written->seek(0);
		auto read = readRecord(written.value());
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read.value(), record);
		EXPECT_FALSE(read->readOnly);
	}

	namespace {
		/** Serializes with an extra key injected into the root, bypassing writeRecord. */
		engine::resource::BufferArchive craft(ref<const ImportRecord> record_) {
			auto extra = engine::resource::BufferArchive {}; {
				auto structured = engine::serialization::StructuredArchive { extra };
				auto root = structured.insertRootSlot().intoStruct();
				root.insertSlot<u64>("futureField") << 42uLL;
				engine::serialization::access::Structure<ImportRecord>::serialize(record_, std::move(root));
			}
			extra.setType(engine::resource::ArchiveType::eSerializedStructure);
			extra.seek(0);
			return extra;
		}
	}

	TEST(ImportRecord, UnknownFieldSkipped) {
		const auto record = makeRecord();
		auto extra = craft(record);
		auto read = readRecord(extra);
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
		EXPECT_EQ(read->source, record.source);
		EXPECT_EQ(read->translatorId, record.translatorId);
		EXPECT_EQ(read->partMap, record.partMap);
	}

	TEST(ImportRecord, UnknownNestedFieldReadOnly) {
		auto extra = engine::resource::BufferArchive {}; {
			auto structured = engine::serialization::StructuredArchive { extra };
			auto root = structured.insertRootSlot().intoStruct();
			root.insertSlot<u64>("@type") << "ImportRecord"_typeId.data;
			root.insertSlot<u16>("version") << ImportRecord::version;
			auto source = root.insertStructSlot("source");
			source.insertSlot<u64>("size") << 5uLL;
			source.insertSlot<u64>("futureNested") << 1uLL;
		}
		extra.setType(engine::resource::ArchiveType::eSerializedStructure);
		extra.seek(0);
		auto read = readRecord(extra);
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
		EXPECT_EQ(read->source.size, 5uLL);
	}

	TEST(ImportRecord, NewerVersionReadOnly) {
		auto record = makeRecord();
		record.storedVersion = ImportRecord::version + 1u;
		auto extra = engine::resource::BufferArchive {}; {
			auto structured = engine::serialization::StructuredArchive { extra };
			engine::serialization::access::Structure<ImportRecord>::serialize(record, structured.insertRootSlot().intoStruct());
		}
		extra.setType(engine::resource::ArchiveType::eSerializedStructure);
		extra.seek(0);
		auto read = readRecord(extra);
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
		EXPECT_EQ(read->source.path, record.source.path);
	}

	TEST(ImportRecord, WriteRefusesReadOnly) {
		auto record = makeRecord();
		record.readOnly = true;
		const auto written = writeRecord(record);
		ASSERT_FALSE(written.has_value());
		EXPECT_EQ(codeOf(written.error()), "IMP0014");
	}

	TEST(ImportRecord, NonAsciiPathRoundTrip) {
		auto record = makeRecord();
		record.source.path = fs::Path { std::filesystem::path { u8"Texturen/Größe_ü.png" }.native() };
		auto written = writeRecord(record);
		ASSERT_TRUE(written.has_value());
		written->seek(0);
		auto read = readRecord(written.value());
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read->source.path, record.source.path);
	}

	namespace {
		template <typename Fn_>
		Result<ImportRecord, engine::diag::Diagnostic> readRootCrafted(Fn_&& fill_) {
			auto extra = engine::resource::BufferArchive {}; {
				auto structured = engine::serialization::StructuredArchive { extra };
				auto root = structured.insertRootSlot().intoStruct();
				fill_(root);
			}
			extra.setType(engine::resource::ArchiveType::eSerializedStructure);
			extra.seek(0);
			return readRecord(extra);
		}

		template <typename Fn_>
		Result<ImportRecord, engine::diag::Diagnostic> readCrafted(Fn_&& fill_) {
			return readRootCrafted([&](auto& root_) {
				root_.template insertSlot<u64>("@type") << "ImportRecord"_typeId.data;
				root_.template insertSlot<u16>("version") << ImportRecord::version;
				fill_(root_);
			});
		}

		template <typename Fn_>
		Result<ImportRecord, engine::diag::Diagnostic> readOverrideCrafted(Fn_&& fill_) {
			return readCrafted([&](auto& root_) {
				auto overrides = root_.insertStructSlot("overrides");
				auto entry = overrides.insertStructSlot("0");
				entry.insertSlot<String>("part") << String { "p" };
				auto list = entry.insertStructSlot("items");
				auto item = list.insertStructSlot("0");
				item.insertSlot<String>("key") << String { "k" };
				auto o = item.insertStructSlot("o");
				fill_(o);
			});
		}
	}

	TEST(ImportRecord, ExcludedAbsentReadsFalse) {
		auto read = readCrafted([](auto& root_) {
			auto parts = root_.insertStructSlot("partMap");
			auto item = parts.insertStructSlot("0");
			item.template insertSlot<String>("key") << String { "image:Unused" };
			item.template insertSlot<u64>("type") << 3uLL;
			item.template insertSlot<u8>("missing") << u8 { 1 };
		});
		ASSERT_TRUE(read.has_value());
		EXPECT_FALSE(read->readOnly);
		ASSERT_EQ(read->partMap.size(), 1uz);
		EXPECT_FALSE(read->partMap.begin()->second.excluded);
		EXPECT_TRUE(read->partMap.begin()->second.missing);
	}

	TEST(ImportRecord, UnknownKeyInOverrideReadOnly) {
		auto read = readOverrideCrafted([](auto& o_) {
			o_.template insertSlot<u8>("kind") << u8 { 1 };
			o_.template insertSlot<String>("v") << String { "x" };
			o_.template insertSlot<u64>("futureNested") << 1uLL;
		});
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
		EXPECT_EQ(read->overrides.size(), 1uz);
	}

	TEST(ImportRecord, UnknownOverrideKindReadOnly) {
		auto read = readOverrideCrafted([](auto& o_) {
			o_.template insertSlot<u8>("kind") << u8 { 9 };
			o_.template insertSlot<u64>("v") << 1uLL;
		});
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
	}

	TEST(ImportRecord, UnknownSettingKindReadOnly) {
		auto read = readCrafted([](auto& root_) {
			auto settings = root_.insertStructSlot("settings");
			auto item = settings.insertStructSlot("0");
			item.template insertSlot<String>("id") << String { "a" };
			item.template insertSlot<u8>("kind") << u8 { 9 };
		});
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
	}

	TEST(ImportRecord, BadHexFailsLoad) {
		for (const auto* hex : { "abc", "zz" }) {
			auto read = readCrafted([&](auto& root_) {
				auto source = root_.insertStructSlot("source");
				source.template insertSlot<String>("hash") << String { hex };
			});
			ASSERT_FALSE(read.has_value());
			EXPECT_EQ(codeOf(read.error()), "IMP0013");
		}
		auto read = readCrafted([](auto& root_) {
			auto source = root_.insertStructSlot("source");
			source.template insertSlot<String>("hash") << String(63uz, 'a');
		});
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(codeOf(read.error()), "IMP0013");
	}

	TEST(ImportRecord, UnsafeStampPathFailsLoad) {
		for (const auto* path : { "/etc/passwd", "C:/Windows/x.txt", "../x.gltf", "a/../../x.gltf" }) {
			auto read = readCrafted([&](auto& root_) {
				auto source = root_.insertStructSlot("source");
				source.template insertSlot<String>("path") << String { path };
			});
			ASSERT_FALSE(read.has_value()) << path;
			EXPECT_EQ(codeOf(read.error()), "IMP0013");
		}
	}

	TEST(ImportRecord, HydrateFailsClosedOnUnsafeStampPath) {
		auto archive = engine::resource::BufferArchive {};

		{
			auto structured = engine::serialization::StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			root.template insertSlot<u64>("@type") << "ImportRecord"_typeId.data;
			root.template insertSlot<u16>("version") << ImportRecord::version;
			auto source = root.insertStructSlot("source");
			source.template insertSlot<String>("path") << String { "../x.gltf" };
		}
		archive.setType(engine::resource::ArchiveType::eSerializedStructure);
		archive.seek(0);
		auto ctx = engine::serialization::LoadContext { static_cast<u64>(archive.totalSize()) };
		ASSERT_TRUE(engine::serialization::validate(archive, 0LL, ctx).has_value());
		archive.seek(0);
		const auto root = engine::serialization::RootScopedSlot {
			archive, engine::serialization::ScopedSlotStateFlag::eClean, &ctx
		}.asStruct();

		auto direct = ImportRecord {};
		EXPECT_FALSE(hydrateRecord(root, direct));

		auto generic = makeRecord();
		engine::serialization::access::Structure<ImportRecord>::hydrate(root, generic);
		EXPECT_TRUE(generic.readOnly);
		EXPECT_EQ(generic.source.path, fs::Path {});
		EXPECT_TRUE(generic.partMap.empty());
	}

	TEST(ImportRecord, UnknownParamKindReadOnly) {
		auto read = readOverrideCrafted([](auto& o_) {
			o_.template insertSlot<u8>("kind") << u8 { 3 };
			o_.template insertSlot<u8>("pkind") << u8 { 7 };
			auto v = o_.insertStructSlot("v");
			v.template insertSlot<f32>("x") << 1.F;
			v.template insertSlot<f32>("y") << 2.F;
			v.template insertSlot<f32>("z") << 3.F;
			v.template insertSlot<f32>("w") << 4.F;
		});
		ASSERT_TRUE(read.has_value());
		EXPECT_TRUE(read->readOnly);
	}

	TEST(ImportRecord, GarbageIsMalformed) {
		auto extra = engine::resource::BufferArchive {};
		for (auto i = 0; i < 3; ++i) {
			extra.push_back(static_cast<_::byte>(0xFF));
		}
		extra.seek(0);
		const auto read = readRecord(extra);
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(codeOf(read.error()), "IMP0013");
		EXPECT_EQ(read.error().message(), "malformed import record");
	}

	TEST(ImportRecord, MissingTypeSlotIsNotARecord) {
		const auto read = readRootCrafted([](auto& root_) {
			root_.template insertSlot<u16>("version") << ImportRecord::version;
		});
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(codeOf(read.error()), "IMP0013");
		EXPECT_EQ(read.error().message(), "not an import record");
	}

	TEST(ImportRecord, WrongTypeIsRejected) {
		const auto read = readRootCrafted([](auto& root_) {
			root_.template insertSlot<u64>("@type") << 1uLL;
		});
		ASSERT_FALSE(read.has_value());
		EXPECT_EQ(codeOf(read.error()), "IMP0013");
		EXPECT_EQ(read.error().message(), "unexpected record type");
	}

	TEST(ImportRecord, WritesCurrentVersion) {
		auto record = makeRecord();
		record.storedVersion = 0u;
		auto written = writeRecord(record);
		ASSERT_TRUE(written.has_value());
		written->seek(0);
		auto read = readRecord(written.value());
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read->storedVersion, ImportRecord::version);
	}
}
