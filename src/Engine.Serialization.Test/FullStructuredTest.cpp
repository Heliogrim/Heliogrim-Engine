#include "pch.h"

/**/

/**/

import Engine.Assets.Type;
import Engine.Common;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace hg::engine::resource;
using namespace hg::engine::serialization;
using namespace hg;

namespace SerializationModule {
	struct TrivialTestClass {
		float x, y, z;
	};

	struct FlatTestClass {
		String name;
		TrivialTestClass subclass;
	};

	struct FlatTestWithArgsClass {
		FlatTestWithArgsClass() = delete;

		explicit FlatTestWithArgsClass(mref<String> name_) :
			name(std::move(name_)),
			subclass() {}

		FlatTestWithArgsClass(cref<FlatTestWithArgsClass>) noexcept = default;

		String name;
		TrivialTestClass subclass;
	};

	struct NestedTestClass {
		String data;
		ptr<TrivialTestClass> nested;
	};

	struct NestedTestWithArgsClass {
		NestedTestWithArgsClass() = delete;

		explicit NestedTestWithArgsClass(mref<String> data_) :
			data(std::move(data_)),
			nested(nullptr) {}

		NestedTestWithArgsClass(cref<NestedTestWithArgsClass>) noexcept = default;

		String data;
		ptr<FlatTestWithArgsClass> nested;
	};
}

/**/

template <>
void access::Structure<::SerializationModule::TrivialTestClass>::serialize(
	const ::SerializationModule::TrivialTestClass& self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<float>("x") << self_.x;
	record_.insertSlot<float>("y") << self_.y;
	record_.insertSlot<float>("z") << self_.z;
}

template <>
void access::Structure<::SerializationModule::TrivialTestClass>::hydrate(
	cref<StructScopedSlot> record_,
	ref<::SerializationModule::TrivialTestClass> target_
) {
	record_.getSlot<float>("x") >> target_.x;
	record_.getSlot<float>("y") >> target_.y;
	record_.getSlot<float>("z") >> target_.z;
}

template <>
void access::Structure<::SerializationModule::FlatTestClass>::serialize(
	const ::SerializationModule::FlatTestClass& self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<String>("name") << self_.name;
	Structure<::SerializationModule::TrivialTestClass>::serialize(self_.subclass, record_.insertStructSlot("subclass"));
}

template <>
void access::Structure<::SerializationModule::FlatTestClass>::hydrate(
	cref<StructScopedSlot> record_,
	ref<::SerializationModule::FlatTestClass> target_
) {
	record_.getSlot<String>("name") >> target_.name;
	Structure<::SerializationModule::TrivialTestClass>::hydrate(record_.getStructSlot("subclass"), target_.subclass);
}

template <>
void access::Structure<::SerializationModule::FlatTestWithArgsClass>::serialize(
	const ::SerializationModule::FlatTestWithArgsClass& self_,
	mref<StructScopedSlot> record_
) {
	// Note: Will be supplied by the constructor arguments
	// slot.insertSlot<String>("name") << self_->name;
	Structure<::SerializationModule::TrivialTestClass>::serialize(self_.subclass, record_.insertStructSlot("subclass"));
}

template <>
void access::Structure<::SerializationModule::FlatTestWithArgsClass>::hydrate(
	cref<StructScopedSlot> record_,
	ref<::SerializationModule::FlatTestWithArgsClass> target_
) {
	// Note: Will be supplied by the constructor arguments
	// slot.getSlot<String>("name") >> target_.name;
	Structure<::SerializationModule::TrivialTestClass>::hydrate(record_.getStructSlot("subclass"), target_.subclass);
}

template <>
void access::Structure<::SerializationModule::NestedTestClass>::serialize(
	const ::SerializationModule::NestedTestClass& self_,
	mref<StructScopedSlot> record_
) {
	record_.insertSlot<String>("data") << self_.data;
	Structure<::SerializationModule::TrivialTestClass>::serialize(*self_.nested, record_.insertStructSlot("nested"));
}

template <>
void access::Structure<::SerializationModule::NestedTestClass>::hydrate(
	cref<StructScopedSlot> record_,
	ref<::SerializationModule::NestedTestClass> target_
) {
	record_.getSlot<String>("data") >> target_.data;
}

template <>
template <>
decltype(auto) DefaultScheme<::SerializationModule::NestedTestClass>::deserialize<
	access::Structure<::SerializationModule::NestedTestClass>
>(
	_In_ cref<RecordScopedSlot> slot_,
	NewDeleteAllocator&& allocator_
) {
	using access_type = access::Structure<::SerializationModule::NestedTestClass>;

	auto* target = access_type::instantiate(allocator_);
	access_type::hydrate(slot_.asStruct(), *target);

	target->nested = access::Structure<::SerializationModule::TrivialTestClass>::deserialize(
		slot_.asStruct().getRecordSlot("nested"),
		allocator_
	);

	return target;
}

template <>
void access::Structure<::SerializationModule::NestedTestWithArgsClass>::serialize(
	const ::SerializationModule::NestedTestWithArgsClass& self_,
	mref<StructScopedSlot> record_
) {
	// Note: Will be supplied by the constructor arguments
	// slot.insertSlot<String>("data") << self_->data;
	Structure<::SerializationModule::FlatTestWithArgsClass>::serialize(*self_.nested, record_.insertStructSlot("nested"));
}

template <>
void access::Structure<::SerializationModule::NestedTestWithArgsClass>::hydrate(
	cref<StructScopedSlot> record_,
	ref<::SerializationModule::NestedTestWithArgsClass> target_
) {
	// Note: Will be supplied by the constructor arguments
	// slot.getSlot<String>("data") >> target_.data;
}

template <>
template <>
decltype(auto) DefaultScheme<
	::SerializationModule::NestedTestWithArgsClass
>::deserialize<access::Structure<::SerializationModule::NestedTestWithArgsClass>>(
	_In_ cref<RecordScopedSlot> slot_,
	NewDeleteAllocator&& allocator_,
	mref<String> data_,
	mref<String> name_
) {
	using access_type = access::Structure<::SerializationModule::NestedTestWithArgsClass>;

	auto* target = access_type::instantiate(
		allocator_,
		std::move(data_)
	);
	access_type::hydrate(slot_.asStruct(), *target);

	target->nested = access::Structure<::SerializationModule::FlatTestWithArgsClass>::deserialize(
		slot_.asStruct().getRecordSlot("nested"),
		allocator_,
		std::move(name_)
	);

	return target;
}

/**/

namespace SerializationModule {
	TEST(FullStructuredTest, TrivialReconstruct) {

		auto archive = BufferArchive {};
		constexpr TrivialTestClass data {
			.x = 236757726.F,
			.y = 0.34683762F,
			.z = 3256.32423F
		};

		/**/

		{
			auto structured = StructuredArchive { archive };
			constexpr TrivialTestClass source { data };

			::hg::engine::serialization::access::Structure<TrivialTestClass>::serialize(
				source,
				structured.insertRootSlot().intoStruct()
			);
		}

		/**/

		archive.seek(0);

		/**/

		{
			auto structured = StructuredArchive { archive };
			TrivialTestClass restored {};

			::hg::engine::serialization::access::Structure<TrivialTestClass>::hydrate(
				structured.getRootSlot().asStruct(),
				restored
			);

			/**/

			EXPECT_EQ(restored.x, data.x);
			EXPECT_EQ(restored.y, data.y);
			EXPECT_EQ(restored.z, data.z);
		}

	}

	TEST(FullStructuredTest, FlatReconstruct) {

		auto archive = BufferArchive {};
		const FlatTestClass data {
			.name = "Hello World",
			.subclass = TrivialTestClass {
				.x = 46376.F,
				.y = 0.25762F,
				.z = 5235.32F
			}
		};

		/**/

		{
			auto structured = StructuredArchive { archive };
			const FlatTestClass source { data };

			::hg::engine::serialization::access::Structure<FlatTestClass>::serialize(
				source,
				structured.insertRootSlot().intoStruct()
			);
		}

		/**/

		archive.seek(0);

		/**/

		{
			auto structured = StructuredArchive { archive };
			auto* restored = ::hg::engine::serialization::access::Structure<FlatTestClass>::deserialize(
				structured.getRootSlot(),
				NewDeleteAllocator {}
			);

			/**/

			ASSERT_NE(restored, nullptr);
			EXPECT_EQ(restored->name, data.name);
			EXPECT_EQ(restored->subclass.x, data.subclass.x);
			EXPECT_EQ(restored->subclass.y, data.subclass.y);
			EXPECT_EQ(restored->subclass.z, data.subclass.z);

			delete restored;
		}

	}

	TEST(FullStructuredTest, FlatReconstructWithArgs) {

		auto archive = BufferArchive {};
		const auto data = [] {
			auto tmp = FlatTestWithArgsClass { "Hello World" };
			tmp.subclass = TrivialTestClass {
				.x = 46376.F,
				.y = 0.25762F,
				.z = 5235.32F
			};
			return tmp;
		}();

		/**/

		{
			auto structured = StructuredArchive { archive };
			const FlatTestWithArgsClass source { data };

			::hg::engine::serialization::access::Structure<FlatTestWithArgsClass>::serialize(
				source,
				structured.insertRootSlot().intoStruct()
			);
		}

		/**/

		archive.seek(0);

		/**/

		{
			auto structured = StructuredArchive { archive };
			auto* restored = ::hg::engine::serialization::access::Structure<FlatTestWithArgsClass>::deserialize(
				structured.getRootSlot(),
				NewDeleteAllocator {},
				clone(data.name)
			);

			/**/

			ASSERT_NE(restored, nullptr);
			EXPECT_EQ(restored->name, data.name);
			EXPECT_EQ(restored->subclass.x, data.subclass.x);
			EXPECT_EQ(restored->subclass.y, data.subclass.y);
			EXPECT_EQ(restored->subclass.z, data.subclass.z);

			delete restored;
		}
	}

	TEST(FullStructuredTest, NestedReconstruct) {

		auto archive = BufferArchive {};
		const auto holder = make_uptr<TrivialTestClass>(46376.F, 0.25762F, 5235.32F);
		const NestedTestClass data {
			.data = "Hello World",
			.nested = holder.get()
		};

		/**/

		{
			auto structured = StructuredArchive { archive };
			const NestedTestClass source { data };

			::hg::engine::serialization::access::Structure<NestedTestClass>::serialize(
				source,
				structured.insertRootSlot().intoStruct()
			);
		}

		/**/

		archive.seek(0);

		/**/

		{
			auto structured = StructuredArchive { archive };
			auto* restored = ::hg::engine::serialization::access::Structure<NestedTestClass>::deserialize(
				structured.getRootSlot(),
				NewDeleteAllocator {}
			);

			/**/

			ASSERT_NE(restored, nullptr);
			EXPECT_EQ(restored->data, data.data);

			ASSERT_NE(restored->nested, nullptr);
			EXPECT_EQ(restored->nested->x, data.nested->x);
			EXPECT_EQ(restored->nested->y, data.nested->y);
			EXPECT_EQ(restored->nested->z, data.nested->z);

			delete std::exchange(restored->nested, nullptr);
			delete restored;
		}

	}

	TEST(FullStructuredTest, NestedReconstructWithArgs) {

		auto archive = BufferArchive {};
		const auto holder = make_uptr<FlatTestWithArgsClass>(
			[] {
				auto tmp = FlatTestWithArgsClass { "Hello World" };
				tmp.subclass = TrivialTestClass {
					.x = 46376.F,
					.y = 0.25762F,
					.z = 5235.32F
				};
				return tmp;
			}()
		);
		const auto source = [nested = holder.get()] {
			auto tmp = NestedTestWithArgsClass { "Hello World" };
			tmp.nested = nested;
			return tmp;
		}();

		/**/

		{
			auto structured = StructuredArchive { archive };
			::hg::engine::serialization::access::Structure<NestedTestWithArgsClass>::serialize(
				source,
				structured.insertRootSlot().intoStruct()
			);
		}

		/**/

		archive.seek(0);

		/**/

		{
			auto structured = StructuredArchive { archive };
			auto* restored = ::hg::engine::serialization::access::Structure<NestedTestWithArgsClass>::deserialize(
				structured.getRootSlot(),
				NewDeleteAllocator {},
				clone(source.data),
				clone(source.nested->name)
			);

			/**/

			ASSERT_NE(restored, nullptr);
			EXPECT_EQ(restored->data, source.data);

			ASSERT_NE(restored->nested, nullptr);
			EXPECT_EQ(restored->nested->name, source.nested->name);

			EXPECT_EQ(restored->nested->subclass.x, source.nested->subclass.x);
			EXPECT_EQ(restored->nested->subclass.y, source.nested->subclass.y);
			EXPECT_EQ(restored->nested->subclass.z, source.nested->subclass.z);

			delete std::exchange(restored->nested, nullptr);
			delete restored;
		}
	}
}

namespace SerializationModule {
	TEST(FullStructuredTest, ShortGuidStringRejected) {

		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			auto record = structured.insertRootSlot().intoStruct();
			record.insertSlot<String>(Symbols::Guid) << String { "abcd" };
			record.insertSlot<String>("named") << String { "abcd" };
		}

		archive.seek(0);

		{
			auto structured = StructuredArchive { archive };
			const auto record = structured.getRootSlot().asStruct();
			EXPECT_EQ(get_guid_slot(record), Guid {});
			// Context-less: rejection is reported through LoadContext only (LoadBoundary.ShortActorGuidRejected).
		}

		archive.clearError();
		archive.seek(0);

		{
			auto structured = StructuredArchive { archive };
			const auto record = structured.getRootSlot().asStruct();
			EXPECT_EQ(get_named_guid_slot(record, "named"), Guid {});
			// Context-less: rejection is reported through LoadContext only (LoadBoundary.ShortActorGuidRejected).
		}
	}
}

namespace SerializationModule {
	TEST(FullStructuredTest, LevelAssetBadLevelDataRejected) {
		for (const auto bad : { "file://nope", "archive://zz", "archive://99999999999999999999", "archive://1-2-3" }) {

			auto archive = BufferArchive {};
			{
				auto structured = StructuredArchive { archive };
				auto record = structured.insertRootSlot().intoStruct();
				record.insertSlot<String>("levelData") << String { bad };
				access::Structure<engine::assets::Asset>::serialize(engine::assets::LevelAsset {}, ::hg::move(record));
			}

			archive.seek(0);

			engine::assets::LevelAsset asset {};
			{
				auto structured = StructuredArchive { archive };
				access::Structure<engine::assets::LevelAsset>::hydrate(structured.getRootSlot().asStruct(), asset);
			}

			// Context-less: rejection is reported through LoadContext only (LoadBoundary.LevelAssetBadLevelDataRejected).
			// A rejected url leaves the default (null) archive url.
			ASSERT_TRUE(asset.getLevelData().is<engine::storage::ArchiveUrl>()) << bad;
			EXPECT_EQ(asset.getLevelData().as<engine::storage::ArchiveUrl>().guid(), engine::resource::ArchiveGuid {}) << bad;
		}
	}
}

namespace SerializationModule {
	TEST(FullStructuredTest, TextureAssetInvalidImageCountIgnored) {

		auto archive = BufferArchive {};
		{
			auto source = engine::assets::TextureAsset {};
			source.addSourceImage(AssetGuid { 1uL, 2u, 3u, 4uLL });
			auto structured = StructuredArchive { archive };
			access::Structure<engine::assets::TextureAsset>::serialize(source, structured.insertRootSlot().intoStruct());
		}

		// Layout after the key: seq type (1 byte), size (8 bytes), count (8 bytes); ~0 reads back as count -1.
		constexpr auto key = "images"sv;
		const auto text = std::string_view { reinterpret_cast<const char*>(archive.data()), archive.size() };
		const auto at = text.find(key);
		ASSERT_NE(at, std::string_view::npos);
		const auto seqAt = at + key.size();
		ASSERT_EQ(archive[seqAt], static_cast<_::byte>(StructureSlotType::eSeq));
		constexpr auto invalidCount = ~0uLL;
		std::memcpy(&archive[seqAt + 9uLL], &invalidCount, sizeof(invalidCount));

		archive.seek(0);

		engine::assets::TextureAsset target {};
		{
			auto structured = StructuredArchive { archive };
			EXPECT_NO_THROW(access::Structure<engine::assets::TextureAsset>::hydrate(structured.getRootSlot().asStruct(), target));
		}
		EXPECT_FALSE(target.hasSourceImage(AssetGuid { 1uL, 2u, 3u, 4uLL }));
	}
}

namespace SerializationModule {
	namespace {
		namespace assets = engine::assets;
		namespace material = engine::graphics::material;

		template <class AssetType_>
		void saveMaterialRecord(ref<const AssetType_> source_, ref<BufferArchive> archive_);

		/* Loads like the asset loader does; returns the reported diagnostic codes. */
		template <class AssetType_>
		[[nodiscard]] Vector<String> loadMaterialRecord(ref<BufferArchive> archive_, ref<AssetType_> target_);

		[[nodiscard]] bool sameBytes(ref<BufferArchive> lhs_, ref<BufferArchive> rhs_);

		/* A raw stored entry: `omit_` drops those keys, `empty_` stores one as an unfilled record, `extra_` names the struct that gets an unknown one. */
		struct EntryShape {
			Vector<StringView> omit_ {};
			StringView extra_ {};
			StringView empty_ {};

			[[nodiscard]] bool has(const StringView key_) const {
				return not std::ranges::contains(omit_, key_);
			}


			/* True if the writer has to fill `stored_`; `empty_` leaves it unfilled. */
			[[nodiscard]] bool writes(ref<StructScopedSlot> slot_, const StringView key_, const StringView stored_) const {
				if (empty_ == key_) {
					std::ignore = slot_.insertSlot<void>(stored_);
					return false;
				}

				return has(key_);
			}

			[[nodiscard]] bool writes(ref<StructScopedSlot> slot_, const StringView key_) const {
				return writes(slot_, key_, key_);
			}
		};

		void writeExtra(ref<StructScopedSlot> slot_, ref<const EntryShape> shape_, const StringView level_);

		void writeValue(mref<StructScopedSlot> value_, const u8 tag_, ref<const EntryShape> shape_);

		void writeOverride(ref<SeqScopedSlot> seq_, StringView label_, const u8 tag_, ref<const EntryShape> shape_ = {});

		void writeInput(ref<SeqScopedSlot> seq_, StringView label_, const u8 type_, const u8 kind_, ref<const EntryShape> shape_ = {});

		void writeStaticSet(ref<SeqScopedSlot> seq_, ref<const EntryShape> shape_, const ptr<const EntryShape> value_ = nullptr);

		/* A record holding only the sequence `key_`, filled by `write_`, plus the asset header. */
		template <class AssetType_, class Fn_>
		void saveRawRecord(const StringView key_, Fn_&& write_, ref<BufferArchive> archive_);
	}

	TEST(FullStructuredTest, MaterialPrototypeRoundTrip) {

		assets::GraphicsMaterialPrototype source {};
		source.setModule("surface/lit");
		source.setInputs(
			{
				material::MaterialInput {
					"useNormal",
					material::MaterialInputType::eBool,
					material::MaterialInputKind::eStatic,
					false,
					material::MaterialValue { true }
				},
				material::MaterialInput {
					"tint",
					material::MaterialInputType::eVec4,
					material::MaterialInputKind::eInstance,
					true,
					material::MaterialValue { std::array { 0.25F, 0.5F, 0.75F, 1.F } }
				}
			}
		);
		source.setStaticSets(
			{
				assets::MaterialStaticSet {
					"detail",
					{
						{ "useNormal", material::MaterialValue { false } },
						{ "scale", material::MaterialValue { std::array { 2.F, 0.F, 0.F, 0.F } } }
					}
				}
			}
		);

		auto archive = BufferArchive {};
		saveMaterialRecord(source, archive);

		assets::GraphicsMaterialPrototype target {};
		EXPECT_TRUE(loadMaterialRecord(archive, target).empty());

		EXPECT_EQ(target.module(), "surface/lit");
		ASSERT_EQ(target.inputs().size(), 2uLL);
		EXPECT_EQ(target.inputs()[0].label, "useNormal");
		EXPECT_EQ(target.inputs()[1].type, material::MaterialInputType::eVec4);
		EXPECT_EQ(target.inputs()[1].kind, material::MaterialInputKind::eInstance);
		EXPECT_TRUE(target.inputs()[1].overridable);
		EXPECT_EQ((target.inputs()[1].fallback.as<std::array<f32, 4>>()[2]), 0.75F);
		ASSERT_EQ(target.staticSets().size(), 1uLL);
		EXPECT_EQ(target.staticSets()[0].name, "detail");
		ASSERT_EQ(target.staticSets()[0].values.size(), 2uLL);
		EXPECT_FALSE(target.staticSets()[0].values[0].value.as<bool>());

		auto again = BufferArchive {};
		saveMaterialRecord(target, again);
		EXPECT_TRUE(sameBytes(archive, again));
	}

	TEST(FullStructuredTest, MaterialRoundTrip) {

		assets::GraphicsMaterial source {};
		source.setPrototype(AssetGuid { 1uL, 2u, 3u, 4uLL });
		source.setParent(AssetGuid { 5uL, 6u, 7u, 8uLL });
		source.setStaticSet("detail");
		source.setOverrides(
			{
				{ "flag", material::MaterialValue { true } },
				{ "count", material::MaterialValue { u32 { 42u } } },
				{ "tint", material::MaterialValue { std::array { 1.F, 2.F, 3.F, 4.F } } },
				{ "albedo", material::MaterialValue { Guid { 9uL, 10u, 11u, 12uLL } } },
				{ "noTexture", material::MaterialValue { Guid {} } }
			}
		);

		auto archive = BufferArchive {};
		saveMaterialRecord(source, archive);

		assets::GraphicsMaterial target {};
		EXPECT_TRUE(loadMaterialRecord(archive, target).empty());

		EXPECT_EQ(target.prototype(), source.prototype());
		EXPECT_EQ(target.parent(), source.parent());
		EXPECT_EQ(target.staticSet(), "detail");
		ASSERT_EQ(target.overrides().size(), 5uLL);
		EXPECT_EQ(target.overrides()[0].label, "flag");
		EXPECT_TRUE(target.overrides()[0].value.as<bool>());
		EXPECT_EQ(target.overrides()[1].value.as<u32>(), 42u);
		EXPECT_EQ((target.overrides()[2].value.as<std::array<f32, 4>>()[3]), 4.F);
		EXPECT_EQ(target.overrides()[3].value.as<Guid>(), (Guid { 9uL, 10u, 11u, 12uLL }));
		EXPECT_EQ(target.overrides()[4].value.as<Guid>(), Guid {});

		auto again = BufferArchive {};
		saveMaterialRecord(target, again);
		EXPECT_TRUE(sameBytes(archive, again));
	}

	TEST(FullStructuredTest, MaterialUnknownFieldRefusesSave) {

		const auto refuses = []<class AssetType_>(ref<BufferArchive> archive_, AssetType_&& target_, const StringView level_) {
			EXPECT_EQ(loadMaterialRecord(archive_, target_), Vector<String> { "unknown-field" }) << level_;

			const nmpt<const assets::Asset> list[] { &target_ };
			const auto store = assets::checkStoreAllowed(list);
			ASSERT_FALSE(store.has_value()) << level_;
			EXPECT_EQ(store.error().front().code()->key, "save-refused");
		};

		{
			auto archive = BufferArchive {};
			{
				auto structured = StructuredArchive { archive };
				auto record = structured.insertRootSlot().intoStruct();
				record.insertSlot<u32>("future") << 3u;
				access::Structure<assets::Asset>::serialize(assets::GraphicsMaterial {}, ::hg::move(record));
			}
			refuses(archive, assets::GraphicsMaterial {}, "record");
		}

		for (const StringView level : { "entry", "value" }) {
			const EntryShape shape { .extra_ = level };

			auto material = BufferArchive {};
			saveRawRecord<assets::GraphicsMaterial>(
				"overrides",
				[&shape](ref<SeqScopedSlot> seq_) { writeOverride(seq_, "count", u8 { 1u }, shape); },
				material
			);
			refuses(material, assets::GraphicsMaterial {}, level);

			auto prototype = BufferArchive {};
			saveRawRecord<assets::GraphicsMaterialPrototype>(
				"inputs",
				[&shape](ref<SeqScopedSlot> seq_) { writeInput(seq_, "known", u8 { 0u }, u8 { 0u }, shape); },
				prototype
			);
			refuses(prototype, assets::GraphicsMaterialPrototype {}, level);
		}

		auto set = BufferArchive {};
		saveRawRecord<assets::GraphicsMaterialPrototype>(
			"staticSets",
			[](ref<SeqScopedSlot> seq_) { writeStaticSet(seq_, { .extra_ = "entry" }); },
			set
		);
		refuses(set, assets::GraphicsMaterialPrototype {}, "static set");
	}

	TEST(FullStructuredTest, MaterialEntryMissingKeyFails) {

		/* Each key once left out and once stored as an unfilled record. */
		const auto broken = [](const StringView key_, const bool empty_) {
			return empty_ ? EntryShape { .empty_ = key_ } : EntryShape { .omit_ = { key_ } };
		};

		const std::pair<u8, StringView> overrides[] {
			{ u8 { 0u }, "value" },
			{ u8 { 1u }, "value" },
			{ u8 { 2u }, "x" },
			{ u8 { 2u }, "y" },
			{ u8 { 2u }, "z" },
			{ u8 { 2u }, "w" },
			{ u8 { 3u }, "value" },
			{ u8 { 1u }, "label" },
			{ u8 { 1u }, "case" },
			{ u8 { 1u }, "struct" }
		};

		for (const auto empty : { false, true }) {
			for (const auto& [tag, key] : overrides) {
				SCOPED_TRACE(testing::Message() << u32 { tag } << " " << key << (empty ? " empty" : " missing"));

				auto archive = BufferArchive {};
				saveRawRecord<assets::GraphicsMaterial>(
					"overrides",
					[&](ref<SeqScopedSlot> seq_) {
						writeOverride(seq_, "broken", tag, broken(key, empty));
						writeOverride(seq_, "known", u8 { 1u });
					},
					archive
				);

				assets::GraphicsMaterial target {};
				EXPECT_EQ(loadMaterialRecord(archive, target), Vector<String> { "malformed-slot" });
				EXPECT_TRUE(target.overrides().empty());
			}

			for (const StringView key : { "label", "type", "kind", "overridable", "struct", "case", "value" }) {
				SCOPED_TRACE(testing::Message() << "input " << key << (empty ? " empty" : " missing"));

				auto archive = BufferArchive {};
				saveRawRecord<assets::GraphicsMaterialPrototype>(
					"inputs",
					[&](ref<SeqScopedSlot> seq_) { writeInput(seq_, "broken", u8 { 0u }, u8 { 0u }, broken(key, empty)); },
					archive
				);

				assets::GraphicsMaterialPrototype target {};
				EXPECT_EQ(loadMaterialRecord(archive, target), Vector<String> { "malformed-slot" });
				EXPECT_TRUE(target.inputs().empty());
			}

			for (const StringView key : { "name", "struct" }) {
				SCOPED_TRACE(testing::Message() << "static set " << key << (empty ? " empty" : " missing"));

				auto archive = BufferArchive {};
				saveRawRecord<assets::GraphicsMaterialPrototype>(
					"staticSets",
					[&](ref<SeqScopedSlot> seq_) { writeStaticSet(seq_, broken(key, empty)); },
					archive
				);

				assets::GraphicsMaterialPrototype target {};
				EXPECT_EQ(loadMaterialRecord(archive, target), Vector<String> { "malformed-slot" });
				EXPECT_TRUE(target.staticSets().empty());
			}

			for (const StringView key : { "label", "struct", "case", "value" }) {
				SCOPED_TRACE(testing::Message() << "static set value " << key << (empty ? " empty" : " missing"));

				auto archive = BufferArchive {};
				saveRawRecord<assets::GraphicsMaterialPrototype>(
					"staticSets",
					[&](ref<SeqScopedSlot> seq_) {
						const auto value = broken(key, empty);
						writeStaticSet(seq_, {}, &value);
					},
					archive
				);

				assets::GraphicsMaterialPrototype target {};
				EXPECT_EQ(loadMaterialRecord(archive, target), Vector<String> { "malformed-slot" });
				EXPECT_TRUE(target.staticSets().empty());
			}
		}
	}

	TEST(FullStructuredTest, MaterialEmptyValuesRoundTrip) {

		assets::GraphicsMaterialPrototype prototype {};
		prototype.setInputs(
			{
				material::MaterialInput {
					"",
					material::MaterialInputType::eTexture2D,
					material::MaterialInputKind::eInstance,
					false,
					material::MaterialValue { Guid {} }
				}
			}
		);
		prototype.setStaticSets({ assets::MaterialStaticSet { "", {} } });

		auto archive = BufferArchive {};
		saveMaterialRecord(prototype, archive);

		assets::GraphicsMaterialPrototype loaded {};
		EXPECT_TRUE(loadMaterialRecord(archive, loaded).empty());
		ASSERT_EQ(loaded.inputs().size(), 1uLL);
		EXPECT_EQ(loaded.inputs()[0].label, "");
		EXPECT_EQ(loaded.inputs()[0].fallback.as<Guid>(), Guid {});
		ASSERT_EQ(loaded.staticSets().size(), 1uLL);
		EXPECT_EQ(loaded.staticSets()[0].name, "");
		EXPECT_TRUE(loaded.staticSets()[0].values.empty());

		auto again = BufferArchive {};
		saveMaterialRecord(loaded, again);
		EXPECT_TRUE(sameBytes(archive, again));

		const assets::GraphicsMaterial instance {};
		auto instanceArchive = BufferArchive {};
		saveMaterialRecord(instance, instanceArchive);

		assets::GraphicsMaterial loadedInstance {};
		EXPECT_TRUE(loadMaterialRecord(instanceArchive, loadedInstance).empty());
		EXPECT_TRUE(loadedInstance.overrides().empty());

		auto instanceAgain = BufferArchive {};
		saveMaterialRecord(loadedInstance, instanceAgain);
		EXPECT_TRUE(sameBytes(instanceArchive, instanceAgain));
	}

	TEST(FullStructuredTest, MaterialUnknownValueCaseFails) {

		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			auto record = structured.insertRootSlot().intoStruct();
			auto seq = record.insertSlot<void>("overrides").intoSeq();
			writeOverride(seq, "future", u8 { 4u });
			writeOverride(seq, "count", u8 { 1u });
			seq.leaveSlot();
			access::Structure<assets::Asset>::serialize(assets::GraphicsMaterial {}, ::hg::move(record));
		}

		assets::GraphicsMaterial target {};
		const auto codes = loadMaterialRecord(archive, target);
		ASSERT_FALSE(codes.empty());
		EXPECT_EQ(codes.front(), "invalid-value");
		EXPECT_TRUE(target.overrides().empty());
	}

	TEST(FullStructuredTest, MaterialInputUnknownTypeOrKindFails) {

		for (const auto [type, kind] : { std::pair<u8, u8> { u8 { 10u }, u8 { 0u } }, std::pair<u8, u8> { u8 { 0u }, u8 { 2u } } }) {
			auto archive = BufferArchive {};
			{
				auto structured = StructuredArchive { archive };
				auto record = structured.insertRootSlot().intoStruct();
				auto seq = record.insertSlot<void>("inputs").intoSeq();
				writeInput(seq, "future", type, kind);
				writeInput(seq, "known", u8 { 0u }, u8 { 0u });
				seq.leaveSlot();
				access::Structure<assets::Asset>::serialize(assets::GraphicsMaterialPrototype {}, ::hg::move(record));
			}

			assets::GraphicsMaterialPrototype target {};
			const auto codes = loadMaterialRecord(archive, target);
			ASSERT_FALSE(codes.empty());
			EXPECT_EQ(codes.front(), "invalid-value");
			EXPECT_TRUE(target.inputs().empty());
		}
	}

	TEST(FullStructuredTest, OldMaterialStillLoads) {

		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			access::Structure<assets::Asset>::serialize(assets::GraphicsMaterial {}, structured.insertRootSlot().intoStruct());
		}

		assets::GraphicsMaterial target {};
		EXPECT_TRUE(loadMaterialRecord(archive, target).empty());
		EXPECT_EQ(target.getTypeId(), assets::GraphicsMaterial::typeId);
		EXPECT_EQ(target.prototype(), AssetGuid {});
		EXPECT_EQ(target.parent(), AssetGuid {});
		EXPECT_TRUE(target.staticSet().empty());
		EXPECT_TRUE(target.overrides().empty());
	}

	TEST(FullStructuredTest, OldMaterialPrototypeStillLoads) {

		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			access::Structure<assets::Asset>::serialize(assets::GraphicsMaterialPrototype {}, structured.insertRootSlot().intoStruct());
		}

		assets::GraphicsMaterialPrototype target {};
		EXPECT_TRUE(loadMaterialRecord(archive, target).empty());
		EXPECT_EQ(target.getTypeId(), assets::GraphicsMaterialPrototype::typeId);
		EXPECT_TRUE(target.module().empty());
		EXPECT_TRUE(target.inputs().empty());
		EXPECT_TRUE(target.staticSets().empty());
	}
}

/**/

namespace SerializationModule {
	namespace {
		template <class AssetType_>
		void saveMaterialRecord(ref<const AssetType_> source_, ref<BufferArchive> archive_) {
			auto structured = StructuredArchive { archive_ };
			access::Structure<AssetType_>::serialize(source_, structured.insertRootSlot().intoStruct());
		}

		template <class AssetType_>
		Vector<String> loadMaterialRecord(ref<BufferArchive> archive_, ref<AssetType_> target_) {
			const MigrationRegistry migrations {};
			engine::diag::CollectingSink sink {};
			auto ctx = LoadContext { static_cast<u64>(archive_.totalSize()), "materials/test" };

			archive_.seek(0);
			{
				const auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx };
				std::ignore = assets::hydrateArchivedAsset(migrations, root.asStruct(), ctx, target_);
			}

			auto finished = ctx.finish(sink, "while loading a material");
			if (not finished.has_value()) {
				for (auto& diagnostic : finished.error()) {
					sink.emit(::hg::move(diagnostic));
				}
			}

			Vector<String> codes {};
			for (const auto& item : sink.items()) {
				codes.emplace_back(item.code()->key);
			}
			return codes;
		}

		bool sameBytes(ref<BufferArchive> lhs_, ref<BufferArchive> rhs_) {
			return std::ranges::equal(std::span { lhs_.data(), lhs_.size() }, std::span { rhs_.data(), rhs_.size() });
		}

		void writeExtra(ref<StructScopedSlot> slot_, ref<const EntryShape> shape_, const StringView level_) {
			if (shape_.extra_ == level_) {
				slot_.insertSlot<u32>("future") << 3u;
			}
		}

		void writeValue(mref<StructScopedSlot> value_, const u8 tag_, ref<const EntryShape> shape_) {
			if (shape_.writes(value_, "case")) {
				value_.insertSlot<u8>("case") << tag_;
			}
			if (tag_ == 2u) {
				for (const auto* const key : { "x", "y", "z", "w" }) {
					if (shape_.writes(value_, key)) {
						value_.insertSlot<f32>(key) << 1.F;
					}
				}
			} else if (shape_.writes(value_, "value")) {
				if (tag_ == 0u) {
					value_.insertSlot<bool>("value") << true;
				} else {
					value_.insertSlot<u32>("value") << 7u;
				}
			}
			writeExtra(value_, shape_, "value");
		}

		void writeOverride(ref<SeqScopedSlot> seq_, StringView label_, const u8 tag_, ref<const EntryShape> shape_) {
			auto entry = seq_.addRecordSlot().intoStruct();
			if (shape_.writes(entry, "label")) {
				entry.insertSlot<string>("label") << String { label_ };
			}
			if (shape_.writes(entry, "struct", "value")) {
				writeValue(entry.insertStructSlot("value"), tag_, shape_);
			}
			writeExtra(entry, shape_, "entry");
		}

		void writeInput(ref<SeqScopedSlot> seq_, StringView label_, const u8 type_, const u8 kind_, ref<const EntryShape> shape_) {
			auto entry = seq_.addRecordSlot().intoStruct();
			if (shape_.writes(entry, "label")) {
				entry.insertSlot<string>("label") << String { label_ };
			}
			if (shape_.writes(entry, "type")) {
				entry.insertSlot<u8>("type") << type_;
			}
			if (shape_.writes(entry, "kind")) {
				entry.insertSlot<u8>("kind") << kind_;
			}
			if (shape_.writes(entry, "overridable")) {
				entry.insertSlot<bool>("overridable") << false;
			}
			if (shape_.writes(entry, "struct", "fallback")) {
				writeValue(entry.insertStructSlot("fallback"), u8 { 1u }, shape_);
			}
			writeExtra(entry, shape_, "entry");
		}

		void writeStaticSet(ref<SeqScopedSlot> seq_, ref<const EntryShape> shape_, const ptr<const EntryShape> value_) {
			auto entry = seq_.addRecordSlot().intoStruct();
			if (shape_.writes(entry, "name")) {
				entry.insertSlot<string>("name") << String { "detail" };
			}
			if (shape_.writes(entry, "struct", "values")) {
				auto values = entry.insertSlot<void>("values").intoSeq();
				if (value_) {
					writeOverride(values, "inner", u8 { 1u }, *value_);
				}
				values.leaveSlot();
			}
			writeExtra(entry, shape_, "entry");
		}

		template <class AssetType_, class Fn_>
		void saveRawRecord(const StringView key_, Fn_&& write_, ref<BufferArchive> archive_) {
			auto structured = StructuredArchive { archive_ };
			auto record = structured.insertRootSlot().intoStruct();
			auto seq = record.insertSlot<void>(key_).intoSeq();
			write_(seq);
			seq.leaveSlot();
			access::Structure<assets::Asset>::serialize(AssetType_ {}, ::hg::move(record));
		}
	}
}
