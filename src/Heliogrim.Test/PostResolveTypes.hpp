#pragma once

#include <tuple>
#include <Engine.ACS/Archetype/ArchetypeLayout.inl.hpp>

#include "SpawnEngine.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim.Actors;
import std;
#endif

namespace HeliogrimApi {
	using namespace ::hg::engine::acs;
	using namespace ::hg;

	class RefHolderActor :
		public InheritMeta<RefHolderActor, Actor> {
	public:
		using InheritMeta::InheritMeta;
		constexpr static type_id typeId { "RefHolderActor"_typeId };

	public:
		ActorRef<Actor> target {};
		ComponentRef<HierarchyComponent> part {};
		ActorRef<CameraActor> camera {};
	};

	struct RefHolderComponent : InheritMeta<RefHolderComponent, HierarchyComponent> {
		using InheritMeta::InheritMeta;
		constexpr static ComponentTypeId typeId { "RefHolderComponent"_typeId };
		RefHolderComponent() = delete;

		ActorRef<Actor> peer {};
	};

	struct RefLinkStub : InheritMeta<RefLinkStub, HierarchyComponent> {
		using InheritMeta::InheritMeta;
		constexpr static ComponentTypeId typeId { "RefLinkStub"_typeId };
		RefLinkStub() = delete;

		ActorRef<Actor> target {};
		u32 tag = 0u;
	};

	class RefLinkActor :
		public InheritArchetype<RefLinkActor, Actor> {
	public:
		using this_type = RefLinkActor;
		constexpr static type_id typeId { "RefLinkActor"_typeId };

		using layout = ActorLayout<Slot<"link", RefLinkStub, Children<Slot<"spare", RefLinkStub>>>>;

	public:
		explicit RefLinkActor(cref<ActorInitializer> initializer_);
	};

	struct PartTarget {
		ActorGuid actor;
		ComponentGuid component;
	};

	void registerPostResolveSchemes(ref<test_engine::SpawnEngine> engine_);

	[[nodiscard]] nmpt<Actor> actorByGuid(ref<const ::hg::engine::core::Level> level_, const ActorGuid guid_);

	/* An invalid guid leaves its ref out; `ownComponent_` adds a `RefHolderComponent` whose peer is `target_`. */
	void writeRefHolder(
		ref<engine::serialization::StructScopedSlot> actor_,
		const ActorGuid self_,
		const ActorGuid target_,
		ref<const Opt<PartTarget>> part_,
		const ActorGuid camera_ = {},
		const Opt<ComponentGuid> ownComponent_ = None
	);

	/* Writes a level archive; `write_` adds the actor records. */
	void writeLevel(ref<::hg::engine::resource::BufferArchive> archive_, const auto& write_) {
		namespace ser = ::hg::engine::serialization;
		auto structured = ser::StructuredArchive { archive_ };
		auto root = structured.insertRootSlot().intoStruct();
		ser::access::Structure<::hg::math::Bounding>::serialize(::hg::math::Bounding {}, root.insertStructSlot("bounding"));
		auto actors = root.insertRecordSlot(ser::Symbols::Components).intoSeq();
		write_(actors);
	}

	// Loads from the start of `archive_` and expects success without errors.
	[[nodiscard]] Arci<::hg::engine::core::Level> loadExpectingSuccess(
		ref<::hg::engine::resource::BufferArchive> archive_,
		ref<::hg::engine::diag::CollectingSink> sink_,
		mref<Arci<::hg::engine::core::Level>> into_ = nullptr
	);

	[[nodiscard]] size_t codes(ref<const ::hg::engine::diag::CollectingSink> sink_, const StringView key_);

	void expectSaveRefused(ref<const ::hg::engine::core::Level> level_);

	// `holder_` is a `RefHolderActor` whose `target` is bound to `target_`.
	void expectTarget(ref<const ::hg::engine::core::Level> level_, const ActorGuid holder_, const ActorGuid target_);
}

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefHolderActor>::serialize(
	cref<HeliogrimApi::RefHolderActor> self_,
	mref<StructScopedSlot> record_
);

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefHolderActor>::hydrate(
	cref<StructScopedSlot> record_,
	ref<HeliogrimApi::RefHolderActor> target_
);

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefHolderComponent>::serialize(
	cref<HeliogrimApi::RefHolderComponent> self_,
	mref<StructScopedSlot> record_
);

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefHolderComponent>::hydrate(
	cref<StructScopedSlot> record_,
	ref<HeliogrimApi::RefHolderComponent> target_
);

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefLinkStub>::serialize(
	cref<HeliogrimApi::RefLinkStub> self_,
	mref<StructScopedSlot> record_
);

template <>
void hg::engine::serialization::access::Structure<HeliogrimApi::RefLinkStub>::hydrate(
	cref<StructScopedSlot> record_,
	ref<HeliogrimApi::RefLinkStub> target_
);

template <>
struct hg::engine::serialization::access::StructureRefs<HeliogrimApi::RefHolderActor> {
	constexpr static auto refs = std::tuple {
		::hg::engine::acs::StructureRef { "target", &HeliogrimApi::RefHolderActor::target },
		::hg::engine::acs::StructureRef { "part", &HeliogrimApi::RefHolderActor::part },
		::hg::engine::acs::StructureRef { "camera", &HeliogrimApi::RefHolderActor::camera }
	};
};

template <>
struct hg::engine::serialization::access::StructureRefs<HeliogrimApi::RefHolderComponent> {
	constexpr static auto refs = std::tuple {
		::hg::engine::acs::StructureRef { "peer", &HeliogrimApi::RefHolderComponent::peer }
	};
};

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::RefLinkStub> {
public:
	constexpr static std::array fields {
		HG_LAYOUT_RAW(HeliogrimApi::RefLinkStub, tag, ::hg::u32)
	};
	constexpr static auto refs = std::tuple { &HeliogrimApi::RefLinkStub::target };
};

template <>
struct hg::engine::serialization::access::StructureRefs<HeliogrimApi::RefLinkStub> {
	constexpr static auto refs = std::tuple {
		::hg::engine::acs::StructureRef { "target", &HeliogrimApi::RefLinkStub::target }
	};
};
