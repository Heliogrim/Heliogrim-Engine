#include "pch.h"

/**/

#include "PostResolveTypes.hpp"

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

import Engine.ACS;
import Engine.Common;
import Engine.Level;
import Engine.Serialization;
import Engine.Serialization.Structures;

using namespace HeliogrimApi;
using namespace hg::engine::serialization;

RefLinkActor::RefLinkActor(cref<ActorInitializer> initializer_) :
	InheritArchetype(initializer_) {}

template class hg::InheritArchetype<RefLinkActor, hg::Actor>;

template <>
void access::Structure<RefHolderActor>::serialize(cref<RefHolderActor> self_, mref<StructScopedSlot> record_) {
	Structure<hg::Actor>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<RefHolderActor>::hydrate(cref<StructScopedSlot> record_, ref<RefHolderActor> target_) {
	Structure<hg::Actor>::hydrate(record_, target_);
}

template <>
void access::Structure<RefHolderComponent>::serialize(cref<RefHolderComponent> self_, mref<StructScopedSlot> record_) {
	Structure<hg::HierarchyComponent>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<RefHolderComponent>::hydrate(cref<StructScopedSlot> record_, ref<RefHolderComponent> target_) {
	Structure<hg::HierarchyComponent>::hydrate(record_, target_);
}

template <>
void access::Structure<RefLinkStub>::serialize(cref<RefLinkStub> self_, mref<StructScopedSlot> record_) {
	Structure<hg::HierarchyComponent>::serialize(self_, ::hg::move(record_));
}

template <>
void access::Structure<RefLinkStub>::hydrate(cref<StructScopedSlot> record_, ref<RefLinkStub> target_) {
	Structure<hg::HierarchyComponent>::hydrate(record_, target_);
}

void HeliogrimApi::registerPostResolveSchemes(ref<test_engine::SpawnEngine> engine_) {
	engine_._serialization->addActorScheme<hg::Actor>();
	engine_._serialization->addActorScheme<RefHolderActor>();
	engine_._serialization->addComponentScheme<RefHolderComponent>();
	engine_._serialization->addActorScheme(
		RefLinkActor::typeId,
		MakeArchetypeFnSet(&RefLinkActor::actorClass())
	);
}

nmpt<Actor> HeliogrimApi::actorByGuid(ref<const ::hg::engine::core::Level> level_, const ActorGuid guid_) {
	const auto actors = level_.getActors();
	const auto found = ::hg::FindIf(actors, [&](const auto& actor_) { return actor_->guid() == guid_; });
	if (found != actors.end()) {
		return *found;
	}

	return nullptr;
}

void HeliogrimApi::writeRefHolder(
	ref<StructScopedSlot> actor_,
	const ActorGuid self_,
	const ActorGuid target_,
	ref<const Opt<PartTarget>> part_,
	const ActorGuid camera_,
	const Opt<ComponentGuid> ownComponent_
) {
	actor_.insertSlot<hg::u64>(Symbols::Type) << RefHolderActor::typeId.data;
	insert_named_guid_slot<ActorGuid>(actor_, Symbols::Guid, self_);
	if (target_ != invalid_actor_guid) {
		insert_named_guid_slot<ActorGuid>(actor_, "target", target_);
	}
	if (camera_ != invalid_actor_guid) {
		insert_named_guid_slot<ActorGuid>(actor_, "camera", camera_);
	}
	if (part_.has_value()) {
		auto part = actor_.insertStructSlot("part");
		insert_named_guid_slot<ActorGuid>(part, "actor", part_.value().actor);
		insert_named_guid_slot<ComponentGuid>(part, "component", part_.value().component);
	}

	auto components = actor_.insertRecordSlot(Symbols::Components).intoSeq();
	if (ownComponent_.has_value()) {
		auto component = components.addRecordSlot().intoStruct();
		component.insertSlot<hg::u64>(Symbols::Type) << RefHolderComponent::typeId.data;
		insert_named_guid_slot<ComponentGuid>(component, Symbols::Guid, ownComponent_.value());
		component.insertSlot<hg::s8>(Symbols::Parent) << hg::s8 { -1 };
		insert_named_guid_slot<ActorGuid>(component, "peer", target_);
	}
}

Arci<::hg::engine::core::Level> HeliogrimApi::loadExpectingSuccess(
	ref<::hg::engine::resource::BufferArchive> archive_,
	ref<::hg::engine::diag::CollectingSink> sink_,
	mref<Arci<::hg::engine::core::Level>> into_
) {
	archive_.seek(0);
	auto loaded = ::hg::engine::core::loadLevel(archive_, "t", sink_, ::hg::move(into_));
	EXPECT_TRUE(loaded.has_value());
	EXPECT_FALSE(sink_.hasErrors());
	return loaded.has_value() ? ::hg::move(loaded.value()) : ::hg::engine::core::make_root_like_level();
}

size_t HeliogrimApi::codes(ref<const ::hg::engine::diag::CollectingSink> sink_, const StringView key_) {
	size_t found = 0uz;
	for (const auto& item : sink_.items()) {
		found += item.code() != nullptr && item.code()->key == key_;
	}
	return found;
}

void HeliogrimApi::expectSaveRefused(ref<const ::hg::engine::core::Level> level_) {
	const auto saved = ::hg::engine::core::checkSaveAllowed(level_);
	ASSERT_FALSE(saved.has_value());
	EXPECT_EQ(String { saved.error().front().code()->key }, "save-refused");
}

void HeliogrimApi::expectTarget(ref<const ::hg::engine::core::Level> level_, const ActorGuid holder_, const ActorGuid target_) {
	const auto holder = actorByGuid(level_, holder_);
	ASSERT_NE(holder, nullptr);
	ASSERT_NE(actorByGuid(level_, target_), nullptr);
	const auto target = static_cast<cref<RefHolderActor>>(*holder).target.get();
	ASSERT_TRUE(target.has_value());
	EXPECT_EQ(std::addressof(target.value()), std::addressof(*actorByGuid(level_, target_)));
}
