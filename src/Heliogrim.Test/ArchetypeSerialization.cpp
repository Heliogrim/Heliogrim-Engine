#include "pch.h"

/**/

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Graphics.Components;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg::engine::serialization;
using namespace hg::engine::resource;
using namespace HeliogrimApi;

namespace HeliogrimApi {
	/* Test-local component holding an ActorRef, to exercise the layout fixup table. */

	struct LinkStub : InheritMeta<LinkStub, HierarchyComponent> {
		using InheritMeta::InheritMeta;
		constexpr static ComponentTypeId typeId { "LinkStub"_typeId };
		LinkStub() = delete;

		ActorRef<Actor> target {};
		ComponentRef<HierarchyComponent> part {};
		u32 tag = 0u;
		bool armed = false;
	};

	class TestLinker :
		public InheritArchetype<TestLinker, Actor> {
	public:
		using this_type = TestLinker;
		constexpr static type_id typeId { "TestLinker"_typeId };

		using layout = ActorLayout<Slot<"link", LinkStub>>;

	public:
		explicit TestLinker(cref<ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};

	class TestDeepLinker :
		public InheritArchetype<TestDeepLinker, Actor> {
	public:
		using this_type = TestDeepLinker;
		constexpr static type_id typeId { "TestDeepLinker"_typeId };

		using layout = ActorLayout<Slot<"body", BodyStub, Children<Slot<"link", LinkStub>>>>;

	public:
		explicit TestDeepLinker(cref<ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};
}

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::LinkStub> {
public:
	constexpr static std::array fields {
		HG_LAYOUT_RAW(HeliogrimApi::LinkStub, tag, ::hg::u32),
		HG_LAYOUT_MASK(HeliogrimApi::LinkStub, armed, 0x01u)
	};
	constexpr static auto refs = std::tuple { &HeliogrimApi::LinkStub::target, &HeliogrimApi::LinkStub::part };
};

template <>
struct hg::engine::serialization::access::StructureRefs<HeliogrimApi::LinkStub> {
	constexpr static auto refs = std::tuple {
		::hg::engine::acs::StructureRef { "target", &HeliogrimApi::LinkStub::target },
		::hg::engine::acs::StructureRef { "part", &HeliogrimApi::LinkStub::part }
	};
};

namespace HeliogrimApi {
	/* Plain probes for the copy plan and the field hash; never archetype slots. */

	struct PlanProbe {
		u32 a;
		u32 b;
		bool c;
		u8 pad;
		u16 d;
		f32 e[3];
	};

	struct HashProbe {
		u32 a;
		u32 b;
	};

	// Same streamed field as HashProbe, at another offset (as a larger Debug member before it would do).
	struct HashProbeMoved {
		u64 debugOnly;
		u32 a;
	};

	// Same shape as HashProbe, other member name.
	struct HashProbeRenamed {
		u32 z;
	};
}

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::PlanProbe> {
public:
	constexpr static std::array fields {
		HG_LAYOUT_RAW(HeliogrimApi::PlanProbe, a, ::hg::u32),
		HG_LAYOUT_RAW(HeliogrimApi::PlanProbe, b, ::hg::u32),
		HG_LAYOUT_MASK(HeliogrimApi::PlanProbe, c, 0x01u),
		HG_LAYOUT_RAW(HeliogrimApi::PlanProbe, d, ::hg::u16),
		HG_LAYOUT_RAW(HeliogrimApi::PlanProbe, e, ::hg::f32[3])
	};
};

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::HashProbe> {
public:
	constexpr static std::array fields { HG_LAYOUT_RAW(HeliogrimApi::HashProbe, a, ::hg::u32) };
};

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::HashProbeMoved> {
public:
	constexpr static std::array fields { HG_LAYOUT_RAW(HeliogrimApi::HashProbeMoved, a, ::hg::u32) };
};

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::HashProbeRenamed> {
public:
	constexpr static std::array fields { HG_LAYOUT_RAW(HeliogrimApi::HashProbeRenamed, z, ::hg::u32) };
};

/* Structured schemes of the stub payloads. */

#define HELIOGRIM_TEST_STUB_STRUCTURE(Type_, Field_, Value_) \
	template <> \
	void access::Structure<HeliogrimApi::Type_>::serialize(ref<const HeliogrimApi::Type_> self_, mref<StructScopedSlot> record_) { \
		record_.insertSlot<Value_>(#Field_) << self_.Field_; \
	} \
	template <> \
	void access::Structure<HeliogrimApi::Type_>::hydrate(ref<const StructScopedSlot> record_, ref<HeliogrimApi::Type_> target_) { \
		record_.getSlot<Value_>(#Field_) >> target_.Field_; \
	}

HELIOGRIM_TEST_STUB_STRUCTURE(BodyStub, mass, u64)

HELIOGRIM_TEST_STUB_STRUCTURE(WheelComponentStub, radius, float)

HELIOGRIM_TEST_STUB_STRUCTURE(HubStub, bolts, u32)

HELIOGRIM_TEST_STUB_STRUCTURE(CameraStub, ticks, u32)

HELIOGRIM_TEST_STUB_STRUCTURE(BigCameraStub, ticks, u32)

HELIOGRIM_TEST_STUB_STRUCTURE(TurretStub, shells, u32)

HELIOGRIM_TEST_STUB_STRUCTURE(LinkStub, tag, u32)

#undef HELIOGRIM_TEST_STUB_STRUCTURE

template class hg::InheritArchetype<HeliogrimApi::TestLinker, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::TestDeepLinker, hg::Actor>;

namespace HeliogrimApi {
	namespace {
		using TankInfo = LayoutInfo<TestTank::layout, TestTank>;
		using LinkerInfo = LayoutInfo<TestLinker::layout, TestLinker>;

		/* Constructed slot memory of `count_` archetype actors. */
		class Slots {
		public:
			Slots(ref<const ActorClass> class_, const u32 count_, const std::byte fill_ = std::byte {}) :
				_class(class_),
				_count(count_),
				_memory(
					static_cast<ptr<std::byte>>(
						::operator new(static_cast<size_t>(count_) * class_.desc().stride, std::align_val_t { class_.desc().align })
					)
				) {
				// Construction leaves padding as it finds it, so a fill makes padding leaks visible.
				std::memset(_memory, std::to_integer<int>(fill_), static_cast<size_t>(count_) * class_.desc().stride);
				_class.ops().construct(_memory, _count, stride(), ::hg::engine::acs::ArchetypeInit { registry() });
			}

			Slots(ref<const Slots>) = delete;

			Slots& operator=(ref<const Slots>) = delete;

			~Slots() {
				_class.ops().destroy(_memory, _count, stride());
				::operator delete(_memory, std::align_val_t { _class.desc().align });
			}

		public:
			[[nodiscard]] u32 stride() const noexcept {
				return _class.desc().stride;
			}

			[[nodiscard]] ptr<std::byte> slot(const u32 index_) const noexcept {
				return _memory + static_cast<size_t>(index_) * stride();
			}

		private:
			[[nodiscard]] static ref<Registry> registry() {
				static Registry instance {};
				return instance;
			}

		private:
			ref<const ActorClass> _class;
			u32 _count;
			ptr<std::byte> _memory;
		};

		template <typename Type_>
		[[nodiscard]] ref<Type_> at(const ptr<std::byte> slot_, const u32 entry_) noexcept {
			return *std::launder(reinterpret_cast<ptr<Type_>>(slot_ + TankInfo::entries[entry_].offset));
		}

		[[nodiscard]] std::string_view leaf(const u32 entry_) noexcept {
			const auto path = TankInfo::slot_path(TankInfo::slot_of(entry_));
			return path.substr(path.rfind('/') + 1uLL);
		}

		void write(const ptr<std::byte> slot_, const u32 entry_, const u32 value_) {
			const auto name = leaf(entry_);
			if (name == "body") {
				at<BodyStub>(slot_, entry_).mass = value_;
			} else if (name == "wheels") {
				at<WheelComponentStub>(slot_, entry_).radius = static_cast<float>(value_);
			} else if (name == "hub") {
				at<HubStub>(slot_, entry_).bolts = value_;
			} else if (name == "camera") {
				at<CameraStub>(slot_, entry_).ticks = value_;
			} else {
				at<TurretStub>(slot_, entry_).shells = value_;
			}
		}

		[[nodiscard]] ref<Actor> actor(ref<const ActorClass> class_, const ptr<std::byte> slot_) noexcept {
			return *std::launder(reinterpret_cast<ptr<Actor>>(slot_ + class_.desc().actorOffset));
		}

		[[nodiscard]] ref<LinkStub> link(const ptr<std::byte> slot_) noexcept {
			return *std::launder(reinterpret_cast<ptr<LinkStub>>(slot_ + LinkerInfo::entries[0].offset));
		}

		[[nodiscard]] u64 read(const ptr<std::byte> slot_, const u32 entry_) {
			const auto name = leaf(entry_);
			if (name == "body") {
				return at<BodyStub>(slot_, entry_).mass;
			}
			if (name == "wheels") {
				return static_cast<u64>(at<WheelComponentStub>(slot_, entry_).radius);
			}
			if (name == "hub") {
				return at<HubStub>(slot_, entry_).bolts;
			}
			if (name == "camera") {
				return at<CameraStub>(slot_, entry_).ticks;
			}
			return at<TurretStub>(slot_, entry_).shells;
		}
	}

	class ArchetypeSerPublic : public ::testing::Test {
	protected:
		uptr<test_engine::SpawnEngine> _engine;

		void SetUp() override {
			_engine = make_uptr<test_engine::SpawnEngine>();
		}

		void TearDown() override {
			_engine.reset();
		}
	};

	TEST_F(ArchetypeSerPublic, StructuredRoundTrip) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, 1u };
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			write(source.slot(0u), entry, 10u + entry);
		}
		actor(tank, source.slot(0u)).setLabel(ActorLabel { "tank-7" });

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			access::Structure<Actor>::serialize(actor(tank, source.slot(0u)), ::hg::move(root));
		}

		archive.seek(0); {
			auto structured = StructuredArchive { archive };
			const auto root = structured.getRootSlot().asStruct();
			const auto components = root.getRecordSlot(Symbols::Components).asStruct();

			EXPECT_TRUE(components.hasRecordSlot("body"));
			EXPECT_TRUE(components.hasRecordSlot("body/wheels/0"));
			EXPECT_TRUE(components.hasRecordSlot("body/wheels/2/hub"));
			EXPECT_TRUE(components.hasRecordSlot("body/camera"));

			auto created = hg::await(CreateActor(&tank, SerializedActor { root })).value();
			ASSERT_NE(created.get(), nullptr);

			const auto slot = reinterpret_cast<ptr<std::byte>>(created.get()) - tank.desc().actorOffset;
			EXPECT_EQ(created->guid(), actor(tank, source.slot(0u)).guid());
			EXPECT_EQ(created->label().text, "tank-7");
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				EXPECT_EQ(read(slot, entry), 10u + entry) << TankInfo::slot_path(TankInfo::slot_of(entry));
			}
		}
	}

	TEST_F(ArchetypeSerPublic, LevelSchemeRoundTrip) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, 1u };
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			write(source.slot(0u), entry, 20u + entry);
		}

		FnSets schemes {};
		schemes.addActorScheme(TestTank::typeId, ::hg::engine::acs::MakeArchetypeFnSet(&tank));
		const auto scheme = schemes.getActorScheme(TestTank::typeId);
		ASSERT_TRUE(scheme.has_value());

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			scheme->serialize(actor(tank, source.slot(0u)), structured.insertRootSlot().intoStruct());
		}

		archive.seek(0);

		auto structured = StructuredArchive { archive };
		const auto created = VolatileActor<> { scheme->deserialize(structured.getRootSlot(), nullptr) };
		ASSERT_NE(created.get(), nullptr);

		const auto slot = reinterpret_cast<ptr<std::byte>>(created.get()) - tank.desc().actorOffset;
		EXPECT_EQ(created->guid(), actor(tank, source.slot(0u)).guid());
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			EXPECT_EQ(read(slot, entry), 20u + entry);
		}
	}

	TEST_F(ArchetypeSerPublic, HydrateSkipsMissingEntries) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots target { tank, 1u };
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			write(target.slot(0u), entry, 30u + entry);
		}

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			auto components = root.insertRecordSlot(Symbols::Components).intoStruct();
		}

		archive.seek(0);

		auto structured = StructuredArchive { archive };
		tank.ops().hydrate(target.slot(0u), structured.getRootSlot().asStruct());
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			EXPECT_EQ(read(target.slot(0u), entry), 30u + entry);
		}
	}

	TEST_F(ArchetypeSerPublic, HydrateReportsMissingAndUnknownEntries) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots target { tank, 1u };

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			auto components = root.insertRecordSlot(Symbols::Components).intoStruct();
			components.insertRecordSlot("bogus/path").intoStruct();
		}

		archive.seek(0);

		LoadContext ctx { 1uLL << 20 };
		const auto root = RootScopedSlot { archive, ScopedSlotStateFlag::eClean, &ctx };
		tank.ops().hydrate(target.slot(0u), root.asStruct());
		EXPECT_TRUE(actor(tank, target.slot(0u)).carriesUnknownData());

		engine::diag::CollectingSink sink {};
		std::ignore = ctx.finish(sink, "archetype");
		u32 missing = 0u;
		u32 unknown = 0u;
		for (const auto& item : sink.items()) {
			missing += item.code() != nullptr && item.code()->key == "missing-field";
			unknown += item.code() != nullptr && item.code()->key == "unknown-field";
		}
		EXPECT_EQ(missing, TankInfo::entry_count);
		EXPECT_EQ(unknown, 1u);
	}

	TEST_F(ArchetypeSerPublic, RefEntryKeyNamesHoldingEntry) {
		ref<const ActorClass> linker = TestDeepLinker::actorClass();
		EXPECT_EQ(linker.refEntryKey(0u).value(), "body/link");
		EXPECT_EQ(linker.refEntryKey(1u).value(), "body/link");
		EXPECT_FALSE(linker.refEntryKey(2u).has_value());
		EXPECT_EQ(CameraActor::actorClass().ops().refEntryKey, nullptr);
		EXPECT_FALSE(CameraActor::actorClass().refEntryKey(0u).has_value());
	}

	TEST_F(ArchetypeSerPublic, UnresolvedArchetypeRefPathNamesEntry) {
		ref<const ActorClass> linker = TestDeepLinker::actorClass();
		const Slots slots { linker, 1u };
		ref<Actor> owner = actor(linker, slots.slot(0u));
		const Vector<ptr<Actor>> homed { &owner };

		PendingRefs list {};
		list.push(actorHolder, 0u, RefTarget { owner.guid(), {} }, nullptr, "target", refl::TypeId<Actor>());
		const Vector<UnresolvedRef> open { UnresolvedRef { list.entries()[0], UnresolvedReason::eNoActor, {} } };
		LoadContext ctx { 1uLL << 20 };
		reportUnresolved(homed, open, ctx);

		engine::diag::CollectingSink sink {};
		std::ignore = ctx.finish(sink, "archetype");
		ASSERT_EQ(sink.items().size(), 1uLL);
		EXPECT_EQ(
			std::get<engine::diag::AssetPath>(sink.items()[0].primary()).recordPath,
			"actor " + encodeGuid4228(owner.guid()) + " / body/link / target"
		);
	}

	TEST_F(ArchetypeSerPublic, WrongClassRecordFails) {
		ref<const ActorClass> body = HeliogrimApi::TestBody::actorClass();
		const Slots source { body, 1u };

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			access::Structure<Actor>::serialize(actor(body, source.slot(0u)), ::hg::move(root));
		}

		archive.seek(0); {
			auto structured = StructuredArchive { archive };
			const auto root = structured.getRootSlot().asStruct();
			const auto created = hg::await(CreateActor(&TestTank::actorClass(), SerializedActor { root })).value();
			EXPECT_EQ(created.get(), nullptr);
		}

		archive.seek(0); {
			// Rejection returns before the universe is touched, so an empty one suffices.
			auto structured = StructuredArchive { archive };
			const auto root = structured.getRootSlot().asStruct();
			const auto spawned = hg::await(SpawnActor(&TestTank::actorClass(), SerializedActor { root }, Universe {})).value();
			EXPECT_FALSE(spawned.has_value());
		}
	}

	// Without an asset database only unbound geometry can round trip.
	TEST_F(ArchetypeSerPublic, StaticGeometryActorStructuredRoundTrip) {
		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots source { cls, 1u };
		actor(cls, source.slot(0u)).setLabel(ActorLabel { "geo-1" });

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			access::Structure<Actor>::serialize(actor(cls, source.slot(0u)), structured.insertRootSlot().intoStruct());
		}

		archive.seek(0);

		auto structured = StructuredArchive { archive };
		const auto root = structured.getRootSlot().asStruct();
		EXPECT_TRUE(root.getRecordSlot(Symbols::Components).asStruct().hasRecordSlot("geometry"));

		auto created = hg::await(CreateActor(&cls, SerializedActor { root })).value();
		ASSERT_NE(created.get(), nullptr);
		EXPECT_EQ(created->guid(), actor(cls, source.slot(0u)).guid());
		EXPECT_EQ(created->label().text, "geo-1");
		EXPECT_FALSE(static_cast<ptr<StaticGeometryActor>>(created.get())->get<"geometry">().getStaticGeometry().isValid());
	}

	TEST_F(ArchetypeSerPublic, ComponentSerialOutOfRangeRejected) {
		auto &registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor<TestTank>();
		const auto handle = registry.handleOf(*created.get());
		constexpr auto componentId = refl::TypeId<HierarchyComponent>();
		const auto &tank = TestTank::actorClass();
		using namespace engine::acs;
		const auto keyOf = [&](const ComponentSerial serial_) { return ComponentKey { handle.uid(), handle.location(), serial_ }; };
		EXPECT_NE(registry.resolveComponent(keyOf(ComponentSerial { 0u }), componentId), nullptr);
		EXPECT_EQ(registry.resolveComponent(keyOf(invalidSerial), componentId), nullptr);
		EXPECT_EQ(registry.resolveComponent(keyOf(ComponentSerial { static_cast<u32>(tank.componentOffsets().size()) }), componentId), nullptr);
		// Right serial, wrong entry type.
		EXPECT_EQ(registry.resolveComponent(keyOf(ComponentSerial { 0u }), refl::TypeId<LinkStub>()), nullptr);
	}

	TEST_F(ArchetypeSerPublic, ResolveComponentByOwnStubType) {
		struct NoOwnMeta : HierarchyComponent {};
		static_assert(not HasOwnMetaClass<NoOwnMeta>);
		static_assert(HasOwnMetaClass<BodyStub>);
		static_assert(not IsConstructibleComponent<NoOwnMeta>);

		auto &registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor<TestTank>();
		const auto handle = registry.handleOf(*created.get());
		const auto key = engine::acs::ComponentKey { handle.uid(), handle.location(), engine::acs::ComponentSerial { 0u } };
		const auto root = created->getRootComponent();
		ASSERT_TRUE(root.has_value());
		EXPECT_EQ(registry.resolveComponent(key, refl::TypeId<BodyStub>()), &root.value());
	}

	TEST_F(ArchetypeSerPublic, ActorRefWrongClassResolvesNull) {
		auto &registry = *engine::ActorModule::get()->getRegistry();
		auto created = CreateActor<TestTank>();
		const auto handle = registry.handleOf(*created.get());

		EXPECT_NE(registry.resolve(handle, refl::TypeId<TestTank>()), nullptr);
		EXPECT_NE(registry.resolve(handle, refl::TypeId<Actor>()), nullptr);
		EXPECT_EQ(registry.resolve(handle, refl::TypeId<TestLinker>()), nullptr);
	}

	TEST(ArchetypeSer, StaticGeometryActorLayoutRoundTrip) {
		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots source { cls, 2u };
		const Slots target { cls, 2u };

		Vector<std::byte> bytes {};
		cls.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		ASSERT_TRUE(cls.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes).has_value());

		auto& loaded = static_cast<ref<StaticGeometryActor>>(actor(cls, target.slot(1u)));
		EXPECT_FALSE(loaded.get<"geometry">().getStaticGeometry().isValid());
		EXPECT_TRUE(loaded.get<"geometry">().getInstanceMaterials().empty());
	}

	// Material slots from file data must not exceed the resolved geometry's mesh materials.
	TEST(ArchetypeSer, StaticGeometryLayoutRejectsSlotsBeyondMeshMaterials) {
		using StaticGeometryLayout = access::Layout<StaticGeometryComponent>;
		struct Access : AssetHandle {
			static auto guidMember() noexcept { return &Access::_guid; }
			static auto typeMember() noexcept { return &Access::_type; }
			static auto refMember() noexcept { return &Access::_ref; }
		};

		auto geometry = engine::assets::StaticGeometry {
			AssetGuid { 1uL, 2u, 3u, 4uLL }, StringView { "geometry" }, engine::assets::AssetReferenceUrl {}, engine::assets::AssetUrl {}, Vector<fs::Url> {},
			AutoArray<AssetGuid> { invalid_asset_guid, invalid_asset_guid }
		};
		StaticGeometryAssetHandle handle {};
		handle.*Access::guidMember() = geometry.getAssetGuid();
		handle.*Access::typeMember() = engine::assets::StaticGeometry::typeId;
		handle.*Access::refMember() = Some(static_cast<ref<engine::assets::Asset>>(geometry));
		ASSERT_TRUE(handle.isValid());

		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots slots { cls, 1u };
		auto& component = static_cast<ref<StaticGeometryActor>>(actor(cls, slots.slot(0u))).get<"geometry">();
		const auto setSlots = [&component](const u64 count_) {
			std::memcpy(reinterpret_cast<std::byte*>(&component) + StaticGeometryLayout::fields[0].offset, &count_, sizeof(count_));
		};

		setSlots(3uLL);
		EXPECT_FALSE(StaticGeometryLayout::acceptGeometry(component, handle));
		EXPECT_FALSE(component.getStaticGeometry().isValid());

		setSlots(2uLL);
		EXPECT_TRUE(StaticGeometryLayout::acceptGeometry(component, handle));
		EXPECT_TRUE(component.getStaticGeometry().isValid());
	}

	// A material index past the layout capacity is ignored instead of tripping dumpAssets later.
	TEST(ArchetypeSer, StaticGeometryInstanceMaterialBeyondCapacityIgnored) {
		using StaticGeometryLayout = access::Layout<StaticGeometryComponent>;
		struct Access : AssetHandle {
			static auto guidMember() noexcept { return &Access::_guid; }
			static auto typeMember() noexcept { return &Access::_type; }
			static auto refMember() noexcept { return &Access::_ref; }
		};

		auto geometry = engine::assets::StaticGeometry {
			AssetGuid { 1uL, 2u, 3u, 4uLL }, StringView { "geometry" }, engine::assets::AssetReferenceUrl {}, engine::assets::AssetUrl {},
			Vector<fs::Url> {}, AutoArray<AssetGuid>(StaticGeometryLayout::material_capacity + 4uLL, invalid_asset_guid)
		};
		StaticGeometryAssetHandle handle {};
		handle.*Access::guidMember() = geometry.getAssetGuid();
		handle.*Access::typeMember() = engine::assets::StaticGeometry::typeId;
		handle.*Access::refMember() = Some(static_cast<ref<engine::assets::Asset>>(geometry));

		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots slots { cls, 1u };
		auto& component = static_cast<ref<StaticGeometryActor>>(actor(cls, slots.slot(0u))).get<"geometry">();
		ASSERT_TRUE(component.setStaticGeometry(handle));

		GraphicsMaterialAssetHandle material {};
		component.setInstanceMaterial(static_cast<u16>(StaticGeometryLayout::material_capacity), material);
		EXPECT_TRUE(component.getInstanceMaterials().empty());

		component.setInstanceMaterial(static_cast<u16>(StaticGeometryLayout::material_capacity - 1uLL), material);
		EXPECT_EQ(component.getInstanceMaterials().size(), StaticGeometryLayout::material_capacity);
	}

	// Level.Structured.cpp hydrate looks the scheme up by the Symbols::Type key that Structure<Actor> writes.
	TEST(ArchetypeSer, LevelTypeKeyFindsGeometryScheme) {
		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots source { cls, 1u };
		EXPECT_EQ(actor(cls, source.slot(0u)).getMetaClass()->typeId(), StaticGeometryActor::typeId);

		FnSets schemes {};
		schemes.addActorScheme(StaticGeometryActor::typeId, ::hg::engine::acs::MakeArchetypeFnSet(&cls));

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			access::Structure<Actor>::serialize(actor(cls, source.slot(0u)), structured.insertRootSlot().intoStruct());
		}

		archive.seek(0);

		auto structured = StructuredArchive { archive };
		type_id written {};
		structured.getRootSlot().asStruct().getSlot<u64>(Symbols::Type) >> written.data;
		EXPECT_EQ(written, StaticGeometryActor::typeId);
		EXPECT_TRUE(schemes.getActorScheme(written).has_value());
	}

	TEST(ArchetypeSer, LayoutRoundTrip) {
		constexpr u32 count = 100u;
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, count };
		const Slots target { tank, count };
		for (u32 index = 0u; index < count; ++index) {
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				write(source.slot(index), entry, index * 16u + entry);
			}
		}

		Vector<std::byte> bytes {};
		tank.ops().dumpLayout(source.slot(0u), count, source.stride(), bytes);
		ASSERT_TRUE(tank.ops().loadLayout(target.slot(0u), count, target.stride(), bytes).has_value());

		for (u32 index = 0u; index < count; ++index) {
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				EXPECT_EQ(read(target.slot(index), entry), index * 16u + entry);
			}
		}
	}

	TEST(ArchetypeSer, LayoutHashMismatchFails) {
		ref<const ActorClass> tank = TestTank::actorClass();
		ref<const ActorClass> body = HeliogrimApi::TestBody::actorClass();
		const Slots bodies { body, 1u };
		const Slots tanks { tank, 1u };

		Vector<std::byte> bytes {};
		body.ops().dumpLayout(bodies.slot(0u), 1u, bodies.stride(), bytes);
		EXPECT_FALSE(tank.ops().loadLayout(tanks.slot(0u), 1u, tanks.stride(), bytes).has_value());

		// Same archetype, corrupted hash.
		bytes.clear();
		tank.ops().dumpLayout(tanks.slot(0u), 1u, tanks.stride(), bytes);
		bytes[0] ^= std::byte { 0xFF };
		EXPECT_FALSE(tank.ops().loadLayout(tanks.slot(0u), 1u, tanks.stride(), bytes).has_value());
	}

	[[nodiscard]] engine::acs::Handle testHandle(const u32 index_) {
		using namespace engine::acs;
		return Handle::make(Uid { 0x10000uLL + index_ }, Location::make(DomainId { 1u }, SlotIndex { index_ }));
	}

	TEST_F(ArchetypeSerPublic, LayoutRefsSaveTargetAndPushOnResolve) {
		using namespace ::hg::engine::acs;
		static_assert(sizeof(LayoutFixup) == 48uLL);
		constexpr u32 count = 2u;
		constexpr u64 refCount = 2uLL;
		ref<const ActorClass> linker = TestLinker::actorClass();
		ref<Registry> registry = *::hg::engine::ActorModule::get()->getRegistry();

		const auto home = [&](const ptr<Actor> actor_) {
			return registry.moveActor(actor_, registry.acquireDomain());
		};
		auto b = CreateActor();
		auto c = CreateActor<TestTank>();
		auto d = CreateActor();
		auto e = CreateActor();
		ASSERT_TRUE(d->addComponent<HierarchyComponent>().has_value());

		const ptr<Actor> homedB = home(b.get());
		const ptr<Actor> homedC = home(c.get());
		(void)c.release();
		const ptr<Actor> homedD = home(d.get());
		const ptr<Actor> homedE = home(e.get());

		const auto keyOf = [&](cref<Actor> actor_, const ComponentSerial serial_) {
			const auto handle = registry.handleOf(actor_);
			return ComponentKey { handle.uid(), handle.location(), serial_ };
		};
		const auto* const partD = *homedD->getComponents().begin();
		const auto keyC = keyOf(*homedC, ComponentSerial { 0u });
		const auto keyD = keyOf(*homedD, partD->serial());

		const Slots source { linker, count };
		const Slots target { linker, count };
		RefAccess::handle(link(source.slot(0u)).target) = registry.handleOf(*homedB);
		RefAccess::key(link(source.slot(0u)).part) = keyC;
		RefAccess::handle(link(source.slot(1u)).target) = registry.handleOf(*homedE);
		RefAccess::key(link(source.slot(1u)).part) = keyD;
		for (u32 index = 0u; index < count; ++index) {
			link(source.slot(index)).tag = 7u * index + 1u;
			RefAccess::handle(link(target.slot(index)).target) = testHandle(0x3000u + index);
			RefAccess::epoch(link(target.slot(index)).target) = 5uLL;
			RefAccess::epoch(link(target.slot(index)).part) = 5uLL;
		}

		Vector<std::byte> bytes {};
		linker.ops().dumpLayout(source.slot(0u), count, source.stride(), bytes);

		LayoutHeader header {};
		std::memcpy(&header, bytes.data(), sizeof(header));
		ASSERT_EQ(
			bytes.size(),
			sizeof(LayoutHeader) + count * (header.slotSize + refCount * sizeof(LayoutFixup) + sizeof(ActorGuid))
		);

		const u64 fixupsAt = sizeof(LayoutHeader) + count * header.slotSize;
		std::array<LayoutFixup, count * refCount> fixups {};
		std::memcpy(fixups.data(), bytes.data() + fixupsAt, sizeof(fixups));

		const std::array targets { homedB, homedC, homedE, homedD };
		const std::array kinds { 0u, 1u, 0u, 2u };
		for (u32 index = 0u; index < count * refCount; ++index) {
			EXPECT_EQ(fixups[index].slot, index / 2u);
			EXPECT_EQ(fixups[index].field, index % 2u);
			EXPECT_EQ(fixups[index].kind, kinds[index]);
			const ActorGuid guid = targets[index]->guid();
			EXPECT_EQ(std::memcmp(&fixups[index].actor, &guid, sizeof(guid)), 0);
		}
		EXPECT_EQ(fixups[1].entry, 0u);
		u64 targetHash = 0uLL;
		std::memcpy(&targetHash, &fixups[1].component, sizeof(targetHash));
		EXPECT_EQ(targetHash, TestTank::actorClass().layoutHash());
		const auto partGuid = partD->guid();
		EXPECT_EQ(std::memcmp(&fixups[3].component, &partGuid, sizeof(partGuid)), 0);

		for (u32 index = 0u; index < count; ++index) {
			const ActorGuid guid = actor(linker, source.slot(index)).guid();
			const u64 at = bytes.size() - (count - index) * sizeof(ActorGuid);
			EXPECT_EQ(std::memcmp(bytes.data() + at, &guid, sizeof(guid)), 0);
		}

		ASSERT_TRUE(linker.ops().loadLayout(target.slot(0u), count, target.stride(), bytes).has_value());

		for (u32 index = 0u; index < count; ++index) {
			EXPECT_EQ(link(target.slot(index)).target.handle(), Handle {});
			EXPECT_EQ(RefAccess::epoch(link(target.slot(index)).target), ~0uLL);
			EXPECT_EQ(RefAccess::cached(link(target.slot(index)).target), nullptr);
			EXPECT_EQ(link(target.slot(index)).part.key(), ComponentKey {});
			EXPECT_EQ(RefAccess::epoch(link(target.slot(index)).part), ~0uLL);
			EXPECT_EQ(RefAccess::cached(link(target.slot(index)).part), nullptr);
			EXPECT_EQ(link(target.slot(index)).tag, 7u * index + 1u);
		}

		ASSERT_NE(linker.ops().resolveLayout, nullptr);
		LoadContext ctx { 1uLL << 20 };
		PendingRefs offset {};
		offset.setOwner(5u);
		ctx.setPendingRefs(&offset);
		linker.ops().resolveLayout(target.slot(0u), count, target.stride(), bytes, ctx);
		ASSERT_EQ(offset.size(), count * refCount);
		EXPECT_EQ(offset.owner(), 5u);
		for (u32 index = 0u; index < count * refCount; ++index) {
			EXPECT_EQ(offset.entries()[index].owner, 5u + index / 2u);
			EXPECT_EQ(offset.entries()[index].holder, actorHolder);
			EXPECT_EQ(offset.entries()[index].ordinal, index % 2u);
		}

		PendingRefs list {};
		ctx.setPendingRefs(&list);
		linker.ops().resolveLayout(target.slot(0u), count, target.stride(), bytes, ctx);
		const Vector<ptr<Actor>> owners {
			std::addressof(actor(linker, target.slot(0u))), std::addressof(actor(linker, target.slot(1u)))
		};
		EXPECT_TRUE(resolvePending(owners, list.entries()).empty());
		EXPECT_EQ(link(target.slot(0u)).target.handle(), registry.handleOf(*homedB));
		EXPECT_EQ(link(target.slot(0u)).part.key(), keyC);
		EXPECT_EQ(link(target.slot(1u)).target.handle(), registry.handleOf(*homedE));
		EXPECT_EQ(link(target.slot(1u)).part.key(), keyD);

		// A target that no longer exists is reported with the entry key of the ref.
		const ActorGuid missing = generate_actor_guid();
		std::memcpy(bytes.data() + fixupsAt + offsetof(LayoutFixup, actor), &missing, sizeof(missing));
		ASSERT_TRUE(linker.ops().loadLayout(target.slot(0u), count, target.stride(), bytes).has_value());
		PendingRefs dangling {};
		ctx.setPendingRefs(&dangling);
		linker.ops().resolveLayout(target.slot(0u), count, target.stride(), bytes, ctx);
		const auto unresolved = resolvePending(owners, dangling.entries());
		ASSERT_EQ(unresolved.size(), 1uLL);
		reportUnresolved(owners, unresolved, ctx);

		engine::diag::CollectingSink sink {};
		std::ignore = ctx.finish(sink, "layout");
		ASSERT_EQ(sink.items().size(), 1uLL);
		const auto& location = sink.items()[0].primary();
		ASSERT_TRUE(std::holds_alternative<engine::diag::AssetPath>(location));
		const auto& path = std::get<engine::diag::AssetPath>(location).recordPath;
		EXPECT_TRUE((std::string_view { path.data(), path.size() }.ends_with("link / ref #0")));
		registry.destroyArchetypeActor(homedC);
	}

	TEST(ArchetypeSer, LayoutRestoresSlotGuids) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, 2u };
		const Slots target { tank, 2u };
		ASSERT_NE(actor(tank, target.slot(0u)).guid(), actor(tank, source.slot(0u)).guid());
		ASSERT_NE(actor(tank, source.slot(0u)).guid(), actor(tank, source.slot(1u)).guid());

		// Components hold their own copy of the owner guid, which no accessor reads, so count it in the slot bytes.
		const auto copies = [&](const ActorGuid& guid_) {
			const auto* const bytes = reinterpret_cast<const char*>(target.slot(1u));
			const std::string_view slot { bytes, target.stride() };
			const std::string_view needle { reinterpret_cast<const char*>(&guid_), sizeof(guid_) };
			size_t found = 0uLL;
			for (auto at = slot.find(needle); at != std::string_view::npos; at = slot.find(needle, at + 1uLL)) {
				++found;
			}
			return found;
		};
		const ActorGuid stale = actor(tank, target.slot(1u)).guid();
		const size_t holders = 1uLL + actor(tank, target.slot(1u)).getComponents().size();
		ASSERT_GT(holders, 1uLL);
		ASSERT_EQ(copies(stale), holders);

		Vector<std::byte> bytes {};
		tank.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		ASSERT_TRUE(tank.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes).has_value());

		EXPECT_EQ(actor(tank, target.slot(0u)).guid(), actor(tank, source.slot(0u)).guid());
		EXPECT_EQ(actor(tank, target.slot(1u)).guid(), actor(tank, source.slot(1u)).guid());
		EXPECT_EQ(copies(stale), 0uLL);
		EXPECT_EQ(copies(actor(tank, source.slot(1u)).guid()), holders);

		Vector<std::byte> again {};
		tank.ops().dumpLayout(target.slot(0u), 2u, target.stride(), again);
		EXPECT_EQ(again, bytes);
	}

	TEST(ArchetypeSer, LayoutRejectsInvalidSlotGuid) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, 2u };
		const Slots target { tank, 2u };
		for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
			write(source.slot(0u), entry, 1u + entry);
		}

		Vector<std::byte> bytes {};
		tank.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		const u64 lastGuid = bytes.size() - sizeof(ActorGuid);
		std::memset(bytes.data() + lastGuid, 0, sizeof(ActorGuid));

		const Vector<std::byte> before(target.slot(0u), target.slot(0u) + 2uLL * target.stride());
		const auto result = tank.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, LayoutError::Kind::eInvalidValue);
		EXPECT_EQ(result.error().offset, lastGuid);
		EXPECT_EQ(std::memcmp(before.data(), target.slot(0u), before.size()), 0);
	}

	TEST(ArchetypeSer, LayoutRejectsUnknownFixupKind) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots source { linker, 2u };
		const Slots target { linker, 2u };
		link(source.slot(0u)).tag = 1u;

		Vector<std::byte> bytes {};
		linker.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		const u64 lastFixup = bytes.size() - 2uLL * sizeof(ActorGuid) - sizeof(::hg::engine::acs::LayoutFixup);
		bytes[lastFixup + offsetof(::hg::engine::acs::LayoutFixup, kind)] = std::byte { 3 };

		const Vector<std::byte> before(target.slot(0u), target.slot(0u) + 2uLL * target.stride());
		const auto result = linker.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, LayoutError::Kind::eMismatch);
		EXPECT_EQ(result.error().offset, lastFixup);
		EXPECT_EQ(std::memcmp(before.data(), target.slot(0u), before.size()), 0);
	}

	TEST(ArchetypeSer, LayoutRejectsFixupKindOfOtherFieldType) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots source { linker, 2u };
		const Slots target { linker, 2u };
		// Differs from a fresh slot, so a partial write would show.
		link(source.slot(0u)).tag = 1u;
		link(source.slot(1u)).tag = 1u;

		Vector<std::byte> bytes {};
		linker.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		ASSERT_TRUE(linker.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes).has_value());

		// Fixups alternate between `target` (ActorRef) and `part` (ComponentRef).
		const u64 fixupsAt = bytes.size() - 2uLL * sizeof(ActorGuid) - 4uLL * sizeof(::hg::engine::acs::LayoutFixup);
		const ActorGuid guid = generate_actor_guid();
		const auto rejects = [&](const u64 index_, const u32 kind_, const bool named_) {
			const u64 fixupAt = fixupsAt + index_ * sizeof(::hg::engine::acs::LayoutFixup);
			auto broken = bytes;
			std::memcpy(broken.data() + fixupAt + offsetof(::hg::engine::acs::LayoutFixup, kind), &kind_, sizeof(kind_));
			if (named_) {
				std::memcpy(broken.data() + fixupAt + offsetof(::hg::engine::acs::LayoutFixup, actor), &guid, sizeof(guid));
			}

			const Slots fresh { linker, 2u };
			const Vector<std::byte> before(fresh.slot(0u), fresh.slot(0u) + 2uLL * fresh.stride());
			const auto result = linker.ops().loadLayout(fresh.slot(0u), 2u, fresh.stride(), broken);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().kind, LayoutError::Kind::eMismatch);
			EXPECT_EQ(result.error().offset, fixupAt);
			EXPECT_EQ(std::memcmp(before.data(), fresh.slot(0u), before.size()), 0);
		};
		{
			SCOPED_TRACE("ActorRef with an entry kind");
			rejects(2uLL, 1u, true);
		}
		{
			SCOPED_TRACE("named ComponentRef with the actor kind");
			rejects(1uLL, 0u, true);
		}
		{
			SCOPED_TRACE("empty ComponentRef with an entry kind");
			rejects(3uLL, 1u, false);
		}
	}

	TEST(ArchetypeSer, LayoutResolveWithoutPendingListMarksUnknownData) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots source { linker, 2u };
		const Slots target { linker, 2u };

		Vector<std::byte> bytes {};
		linker.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		const u64 fixupsAt = bytes.size() - 2uLL * sizeof(ActorGuid) - 4uLL * sizeof(::hg::engine::acs::LayoutFixup);
		const ActorGuid guid = generate_actor_guid();
		std::memcpy(bytes.data() + fixupsAt + offsetof(::hg::engine::acs::LayoutFixup, actor), &guid, sizeof(guid));
		ASSERT_TRUE(linker.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes).has_value());

		LoadContext ctx { 1uLL << 20 };
		linker.ops().resolveLayout(target.slot(0u), 2u, target.stride(), bytes, ctx);
		EXPECT_TRUE(actor(linker, target.slot(0u)).carriesUnknownData());
		EXPECT_FALSE(actor(linker, target.slot(1u)).carriesUnknownData());
	}

	TEST(ArchetypeSer, LayoutHashChangesWithRefs) {
		// The hash of this class before fixups carried targets, so dumps from then are rejected.
		EXPECT_NE(TestLinker::actorClass().layoutHash(), 14667323324548337847uLL);
	}

	TEST(ArchetypeSer, FailedLoadLeavesTargetUntouched) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots source { tank, 2u };
		const Slots target { tank, 2u };
		for (u32 index = 0u; index < 2u; ++index) {
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				write(source.slot(index), entry, 1u + entry);
				write(target.slot(index), entry, 900u + entry);
			}
		}

		Vector<std::byte> bytes {};
		tank.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		bytes.pop_back();
		EXPECT_FALSE(tank.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes).has_value());
		for (u32 index = 0u; index < 2u; ++index) {
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				EXPECT_EQ(read(target.slot(index), entry), 900u + entry);
			}
		}

		// Corrupt fixup table: payload is valid, but the last fixup names the wrong slot.
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots links { linker, 2u };
		const Slots linkTarget { linker, 2u };
		::hg::engine::acs::RefAccess::handle(link(linkTarget.slot(1u)).target) = testHandle(42u);
		link(linkTarget.slot(1u)).tag = 99u;

		bytes.clear();
		linker.ops().dumpLayout(links.slot(0u), 2u, links.stride(), bytes);
		const u64 lastSlot = bytes.size() - 2uLL * sizeof(ActorGuid) - sizeof(::hg::engine::acs::LayoutFixup);
		bytes[lastSlot] ^= std::byte { 0x01 };
		const auto result = linker.ops().loadLayout(linkTarget.slot(0u), 2u, linkTarget.stride(), bytes);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, LayoutError::Kind::eMismatch);
		EXPECT_EQ(result.error().offset, lastSlot);
		EXPECT_EQ(link(linkTarget.slot(0u)).tag, 0u);
		EXPECT_EQ(link(linkTarget.slot(1u)).tag, 99u);
		EXPECT_EQ(link(linkTarget.slot(1u)).target.handle(), testHandle(42u));
	}

	/* Layout contract (L1-L8). */

	enum class ProbeEnum : u8 { eA };
	static_assert(not access::raw_copyable_leaf<bool>);
	static_assert(not access::raw_copyable_leaf<ProbeEnum>);
	static_assert(not access::raw_copyable_leaf<ptr<int>>);
	static_assert(access::raw_copyable_leaf<float[3]>);
	static_assert(access::raw_copyable_leaf<u16>);

	TEST(ArchetypeSer, CopyPlanMergesAdjacentRuns) {
		using plan = ::hg::engine::acs::copy_plan<PlanProbe>;
		static_assert(plan::stream_size == 23uLL);
		static_assert(plan::runs.size() == 2uLL);
		static_assert(plan::checks.size() == 1uLL);
		EXPECT_EQ(plan::runs[0].stream, 0uLL);
		EXPECT_EQ(plan::runs[0].member, 0uLL);
		EXPECT_EQ(plan::runs[0].size, 8uLL);
		EXPECT_EQ(plan::runs[1].stream, 9uLL);
		EXPECT_EQ(plan::runs[1].member, 10uLL);
		EXPECT_EQ(plan::runs[1].size, 14uLL);
		EXPECT_EQ(plan::checks[0].stream, 8uLL);
		EXPECT_EQ(plan::checks[0].member, 8uLL);
		EXPECT_EQ(plan::checks[0].mask, 0x01u);
	}

	TEST(ArchetypeSer, LayoutHashChangesWithFields) {
		EXPECT_NE(::hg::engine::acs::field_hash<PlanProbe>(), ::hg::engine::acs::field_hash<HashProbe>());
		EXPECT_NE(::hg::engine::acs::field_hash<HashProbe>(), ::hg::engine::acs::field_hash<HashProbeRenamed>());
	}

	TEST(ArchetypeSer, LayoutHashIgnoresMemberOffsets) {
		static_assert(offsetof(HashProbe, a) != offsetof(HashProbeMoved, a));
		EXPECT_EQ(::hg::engine::acs::field_hash<HashProbe>(), ::hg::engine::acs::field_hash<HashProbeMoved>());
	}

	TEST(ArchetypeSer, BoolFieldTwoRejectedBeforeWrite) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots source { linker, 2u };
		const Slots target { linker, 2u };
		link(source.slot(0u)).tag = 1u;
		link(source.slot(1u)).tag = 2u;
		link(source.slot(1u)).armed = true;
		link(target.slot(0u)).tag = 77u;

		Vector<std::byte> bytes {};
		linker.ops().dumpLayout(source.slot(0u), 2u, source.stride(), bytes);
		// Header 24, then per slot tag (4) and armed (1): slot 1 armed sits at 24 + 5 + 4.
		ASSERT_EQ(bytes[33], std::byte { 1 });
		bytes[33] = std::byte { 2 };

		Vector<std::byte> before(target.slot(0u), target.slot(0u) + 2uLL * target.stride());
		const auto result = linker.ops().loadLayout(target.slot(0u), 2u, target.stride(), bytes);
		ASSERT_FALSE(result.has_value());
		EXPECT_EQ(result.error().kind, LayoutError::Kind::eInvalidValue);
		EXPECT_EQ(result.error().offset, 33uLL);
		EXPECT_EQ(std::memcmp(before.data(), target.slot(0u), before.size()), 0);
	}

	TEST(ArchetypeSer, LayoutMismatchKindAndOffset) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots source { linker, 2u };
		const Slots target { linker, 2u };
		link(source.slot(0u)).tag = 1u;
		link(target.slot(0u)).tag = 77u;
		link(target.slot(1u)).tag = 78u;

		Vector<std::byte> valid {};
		linker.ops().dumpLayout(source.slot(0u), 2u, source.stride(), valid);

		const auto expectMismatch = [&](cref<Vector<std::byte>> bytes_, const u32 count_, const u64 offset_) {
			const auto result = linker.ops().loadLayout(target.slot(0u), count_, target.stride(), bytes_);
			ASSERT_FALSE(result.has_value());
			EXPECT_EQ(result.error().kind, LayoutError::Kind::eMismatch);
			EXPECT_EQ(result.error().offset, offset_);
			EXPECT_EQ(link(target.slot(0u)).tag, 77u);
			EXPECT_EQ(link(target.slot(1u)).tag, 78u);
		};

		// Shorter than the header.
		expectMismatch(Vector<std::byte>(valid.begin(), valid.begin() + sizeof(::hg::engine::acs::LayoutHeader) - 1uLL), 2u, 0uLL);
		// Header names another slot count.
		expectMismatch(valid, 1u, 0uLL);
		// Header fits, the body is one byte short.
		expectMismatch(Vector<std::byte>(valid.begin(), valid.end() - 1), 2u, sizeof(::hg::engine::acs::LayoutHeader));
		// Last fixup names the wrong slot.
		auto fixup = valid;
		const u64 lastFixup = fixup.size() - 2uLL * sizeof(ActorGuid) - sizeof(::hg::engine::acs::LayoutFixup);
		fixup[lastFixup] ^= std::byte { 0x01 };
		expectMismatch(fixup, 2u, lastFixup);

		// The untouched stream still loads.
		ASSERT_TRUE(linker.ops().loadLayout(target.slot(0u), 2u, target.stride(), valid).has_value());
		EXPECT_EQ(link(target.slot(0u)).tag, 1u);
	}

	// Padding and unmasked bits differ between the two sources and must never reach the stream.
	TEST(ArchetypeSer, DumpIsDeterministic) {
		ref<const ActorClass> tank = TestTank::actorClass();
		const Slots first { tank, 3u, std::byte { 0xAA } };
		const Slots second { tank, 3u, std::byte { 0x55 } };
		for (u32 index = 0u; index < 3u; ++index) {
			for (u32 entry = 0u; entry < TankInfo::entry_count; ++entry) {
				write(first.slot(index), entry, index + entry);
				write(second.slot(index), entry, index + entry);
			}
		}

		for (u32 index = 0u; index < 3u; ++index) {
			actor(tank, second.slot(index)).unsafe_set_guid(actor(tank, first.slot(index)).guid());
		}

		Vector<std::byte> a {};
		Vector<std::byte> b {};
		tank.ops().dumpLayout(first.slot(0u), 3u, first.stride(), a);
		tank.ops().dumpLayout(second.slot(0u), 3u, second.stride(), b);
		EXPECT_EQ(a, b);
	}

	TEST(ArchetypeSer, DumpIgnoresUnmaskedBits) {
		ref<const ActorClass> linker = TestLinker::actorClass();
		const Slots first { linker, 2u, std::byte { 0xAA } };
		const Slots second { linker, 2u, std::byte { 0x55 } };
		for (u32 index = 0u; index < 2u; ++index) {
			for (const auto* slots : { &first, &second }) {
				link(slots->slot(index)).tag = index + 1u;
			}
			// Same used bit (0x01), different garbage in the bits outside the mask.
			reinterpret_cast<std::byte&>(link(first.slot(index)).armed) = std::byte { 0xA1 };
			reinterpret_cast<std::byte&>(link(second.slot(index)).armed) = std::byte { 0x5D };
			actor(linker, second.slot(index)).unsafe_set_guid(actor(linker, first.slot(index)).guid());
		}

		Vector<std::byte> a {};
		Vector<std::byte> b {};
		linker.ops().dumpLayout(first.slot(0u), 2u, first.stride(), a);
		linker.ops().dumpLayout(second.slot(0u), 2u, second.stride(), b);
		EXPECT_EQ(a, b);
	}

	TEST(ArchetypeSer, ResolveLayoutOnlyWithAssetsOrRefs) {
		auto engine = make_uptr<test_engine::SpawnEngine>();
		EXPECT_EQ(CameraActor::actorClass().ops().resolveLayout, nullptr);
		EXPECT_NE(StaticGeometryActor::actorClass().ops().resolveLayout, nullptr); // has assets
	}

	TEST_F(ArchetypeSerPublic, RejectedByCheckHookLeavesSlotUntouched) {
		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots source { cls, 1u };
		const Slots target { cls, 1u };

		Vector<std::byte> bytes {};
		cls.ops().dumpLayout(source.slot(0u), 1u, source.stride(), bytes);
		// Material count over capacity: rejected by the check hook, after the header and size fit.
		const u64 tooMany = 17uLL;
		std::memcpy(bytes.data() + sizeof(::hg::engine::acs::LayoutHeader), &tooMany, sizeof(tooMany));
		for (size_t index = 32uLL; index < 48uLL; ++index) {
			bytes[index] = std::byte { 0x5A };
		}

		Vector<std::byte> before(target.slot(0u), target.slot(0u) + target.stride());
		ASSERT_FALSE(cls.ops().loadLayout(target.slot(0u), 1u, target.stride(), bytes).has_value());
		EXPECT_EQ(std::memcmp(before.data(), target.slot(0u), before.size()), 0);
	}

	TEST_F(ArchetypeSerPublic, UnresolvedAssetGuidWarns) {
		ref<const ActorClass> cls = StaticGeometryActor::actorClass();
		const Slots source { cls, 1u };
		const Slots target { cls, 1u };

		Vector<std::byte> bytes {};
		cls.ops().dumpLayout(source.slot(0u), 1u, source.stride(), bytes);
		// The geometry guid follows the header and the u64 material count; a nonzero guid no database knows.
		for (size_t index = 32uLL; index < 48uLL; ++index) {
			bytes[index] = std::byte { 0x5A };
		}
		ASSERT_TRUE(cls.ops().loadLayout(target.slot(0u), 1u, target.stride(), bytes).has_value());

		LoadContext ctx { 1uLL << 20 };
		ASSERT_NE(cls.ops().resolveLayout, nullptr);
		cls.ops().resolveLayout(target.slot(0u), 1u, target.stride(), bytes, ctx);

		engine::diag::CollectingSink sink {};
		std::ignore = ctx.finish(sink, "layout");
		bool unresolved = false;
		for (const auto& item : sink.items()) {
			unresolved = unresolved || (item.code() != nullptr && item.code()->key == "unresolved-reference");
		}
		EXPECT_TRUE(unresolved);
		EXPECT_FALSE(static_cast<ref<StaticGeometryActor>>(actor(cls, target.slot(0u))).get<"geometry">().getStaticGeometry().isValid());
	}
}

namespace HeliogrimApi {
	TEST_F(ArchetypeSerPublic, SecondRootComponentRejected) {
		// The kept root is pooled so the registry owns it; the rejected one is plain heap and dropped by its own deleter.
		constexpr ComponentTypeId bodyType { 0x7E57'0000'0000'00A2uLL };
		_engine->_serialization->addComponentScheme(
			bodyType,
			ComponentFnSet {
				.serialize = [](cref<LogicComponent>, mref<StructScopedSlot>) {},
				.deserialize = [](cref<RecordScopedSlot>, nmpt<engine::acs::Registry> allocator_, ref<Actor> owner_, nmpt<HierarchyComponent> parent_) {
					return VolatileComponent<> { ComponentScheme<BodyStub>::instantiate<void>(allocator_, ComponentGuid { generate_component_guid() }, owner_, parent_).release() };
				}
			}
		);

		constexpr ComponentTypeId rootType { 0x7E57'0000'0000'00A1uLL };
		_engine->_serialization->addComponentScheme(
			rootType,
			ComponentFnSet {
				.serialize = [](cref<LogicComponent>, mref<StructScopedSlot>) {},
				.deserialize = [](cref<RecordScopedSlot>, nmpt<engine::acs::Registry>, ref<Actor> owner_, nmpt<HierarchyComponent> parent_) {
					return VolatileComponent<> {
						new HierarchyComponent { generate_component_guid(), CachedActorPointer { owner_.guid(), &owner_ }, parent_.get() },
						[](ptr<LogicComponent> obj_) { delete obj_; }
					};
				}
			}
		);
		_engine->_serialization->addActorScheme<Actor>();

		auto archive = BufferArchive {}; {
			auto structured = StructuredArchive { archive };
			auto root = structured.insertRootSlot().intoStruct();
			insert_guid_slot(root, ActorGuid { generate_actor_guid() });
			insert_typeId_slot(root, Actor::typeId);
			root.insertSlot<String>("label"sv) << String { "two-roots" };
			auto components = root.insertRecordSlot(Symbols::Components).intoSeq();
			for (const auto type : { bodyType, rootType }) {
				auto record = components.addRecordSlot().intoStruct();
				insert_typeId_slot(record, type);
				record.insertSlot<s8>(Symbols::Parent) << s8 { -1 };
			}
		}

		archive.seek(0);

		auto structured = StructuredArchive { archive };
		const auto scheme = _engine->_serialization->getActorScheme(Actor::typeId);
		ASSERT_TRUE(scheme.has_value());
		const auto actor = scheme->deserialize(structured.getRootSlot(), engine::ActorModule::get()->getRegistry());

		ASSERT_NE(actor, nullptr);
		// Context-less: rejection is reported through LoadContext only (LoadBoundary.SecondRootComponentRejected).
		EXPECT_TRUE(actor->getRootComponent().has_value());
		EXPECT_EQ(actor->getComponents().size(), 1uLL);
	}
}
