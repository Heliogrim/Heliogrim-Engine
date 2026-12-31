#include "pch.h"

/**/

#include "PostResolveTypes.hpp"
#include "SpawnEngine.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;
import Heliogrim.Actors;

using namespace HeliogrimApi;
using namespace hg;
using namespace hg::engine::acs;
using namespace hg::engine::core;
using namespace hg::engine::resource;
using namespace hg::engine::serialization;

namespace hg::test {
	using HeliogrimApi::codes;

	class LevelCopies :
		public ::testing::Test {
	protected:
		LevelCopies() {
			registerPostResolveSchemes(*_engine);
		}

	protected:
		uptr<test_engine::SpawnEngine> _engine = make_uptr<test_engine::SpawnEngine>();
		ref<Registry> _registry = *::hg::engine::ActorModule::get()->getRegistry();
		BufferArchive _archive {};
		BufferArchive _otherArchive {};
		engine::diag::CollectingSink _sink {};
		FreshGuids _guids {};
		const ActorGuid _guidA = generate_actor_guid();
		const ActorGuid _guidB = generate_actor_guid();
		const ComponentGuid _componentB = generate_component_guid();

	protected:
		static void writeHolder(
			auto& actors_,
			const ActorGuid self_,
			const ActorGuid target_,
			const Opt<PartTarget> part_ = None,
			const ActorGuid camera_ = {},
			const Opt<ComponentGuid> ownComponent_ = None
		) {
			auto actor = actors_.addRecordSlot().intoStruct();
			writeRefHolder(actor, self_, target_, part_, camera_, ownComponent_);
		}

		static void writeLink(auto& actors_, const ActorGuid self_, const ActorGuid target_) {
			auto actor = actors_.addRecordSlot().intoStruct();
			actor.template insertSlot<u64>(Symbols::Type) << RefLinkActor::typeId.data;
			insert_named_guid_slot<ActorGuid>(actor, Symbols::Guid, self_);
			actor.template insertSlot<String>("label") << String { "link" };
			auto components = actor.insertRecordSlot(Symbols::Components).intoStruct();
			{
				auto link = components.insertRecordSlot("link").intoStruct();
				insert_named_guid_slot<ActorGuid>(link, "target", target_);
			}
			auto spare = components.insertRecordSlot("link/spare").intoStruct();
			insert_named_guid_slot<ActorGuid>(spare, "target", invalid_actor_guid);
		}

		/* A holds an actor and a component reference to B. */
		void writePair() {
			writeLevel(
				_archive,
				[&](auto& actors_) {
					writeHolder(actors_, _guidA, _guidB, PartTarget { _guidB, _componentB });
					writeHolder(actors_, _guidB, _guidA, None, {}, _componentB);
				}
			);
		}

		[[nodiscard]] Arci<engine::core::Level> copy(ref<FreshGuids> guids_) {
			auto level = make_root_like_level();
			const LevelSource sources[] { { _archive, "t", *level } };
			EXPECT_TRUE(loadLevelCopies(sources, guids_, _sink).has_value());
			return level;
		}

		[[nodiscard]] ActorGuid fresh(const ActorGuid stored_) const {
			return _guids.find(stored_).value();
		}

		[[nodiscard]] static ref<const RefHolderActor> holder(
			ref<const engine::core::Level> level_,
			const ActorGuid guid_
		) {
			return static_cast<ref<const RefHolderActor>>(*actorByGuid(level_, guid_));
		}
	};

	TEST_F(LevelCopies, CopyLivesBesideTheOriginal) {
		writePair();
		const auto original = loadExpectingSuccess(_archive, _sink);

		const auto level = copy(_guids);

		ASSERT_EQ(original->getActors().size(), 2uz);
		ASSERT_EQ(level->getActors().size(), 2uz);
		for (const auto& actor : level->getActors()) {
			EXPECT_EQ(actorByGuid(*original, actor->guid()), nullptr);
		}

		const auto originalPart = actorByGuid(*original, _guidB)->getRootComponent();
		const auto part = actorByGuid(*level, fresh(_guidB))->getRootComponent();
		ASSERT_TRUE(originalPart.has_value());
		ASSERT_TRUE(part.has_value());
		EXPECT_EQ(originalPart.value().guid(), _componentB);
		EXPECT_NE(part.value().guid(), _componentB);
		EXPECT_EQ(part.value().guid(), _guids.find(_componentB).value());

		expectTarget(*original, _guidA, _guidB);
		EXPECT_FALSE(level->carriesUnknownData());
	}

	TEST_F(LevelCopies, ActorAndComponentReferencesPointIntoTheCopy) {
		writePair();
		const auto original = loadExpectingSuccess(_archive, _sink);

		const auto level = copy(_guids);

		expectTarget(*level, fresh(_guidA), fresh(_guidB));
		const auto b = actorByGuid(*level, fresh(_guidB));
		ASSERT_NE(b, nullptr);
		const auto part = holder(*level, fresh(_guidA)).part.get();
		ASSERT_TRUE(part.has_value());
		EXPECT_EQ(std::addressof(part.value()), std::addressof(b->getRootComponent().value()));

		const auto peer = static_cast<ref<const RefHolderComponent>>(b->getRootComponent().value()).peer.get();
		ASSERT_TRUE(peer.has_value());
		EXPECT_EQ(std::addressof(peer.value()), actorByGuid(*level, fresh(_guidA)).get());
	}

	TEST_F(LevelCopies, ArchetypeReferencesPointIntoTheCopy) {
		const auto link = generate_actor_guid();
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeLink(actors_, link, _guidA);
				auto actor = actors_.addRecordSlot().intoStruct();
				writeRefHolder(actor, _guidA, invalid_actor_guid, None);
				auto part = actor.insertStructSlot("part");
				insert_named_guid_slot<ActorGuid>(part, "actor", link);
				part.template insertSlot<String>("entry") << String { "link/spare" };
			}
		);
		const auto original = loadExpectingSuccess(_archive, _sink);

		const auto level = copy(_guids);

		const auto linkActor = actorByGuid(*level, fresh(link));
		ASSERT_NE(linkActor, nullptr);
		const auto handle = _registry.handleOf(*linkActor);
		const auto stub = static_cast<ptr<RefLinkStub>>(
			_registry.resolveComponent(ComponentKey { handle.uid(), handle.location(), ComponentSerial { 0u } }, RefLinkStub::typeId)
		);
		ASSERT_NE(stub, nullptr);
		const auto target = stub->target.get();
		ASSERT_TRUE(target.has_value());
		EXPECT_EQ(std::addressof(target.value()), actorByGuid(*level, fresh(_guidA)).get());

		const auto part = holder(*level, fresh(_guidA)).part.get();
		ASSERT_TRUE(part.has_value());
		EXPECT_EQ(part.value().getOwner(), linkActor.get());
	}

	TEST_F(LevelCopies, ReferenceOutOfTheCopyIsReported) {
		const auto other = make_root_like_level();
		auto* const outside = other->addActor(VolatileActor<> { CreateActor() });
		ASSERT_NE(outside, nullptr);
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, outside->guid()); });

		const auto level = copy(_guids);

		ASSERT_EQ(_sink.items().size(), 1uz);
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 1uz);
		String notes {};
		for (const auto& note : _sink.items().front().notes()) {
			notes += note;
		}
		EXPECT_NE(notes.find(encodeGuid4228(outside->guid())), String::npos);
		EXPECT_EQ(holder(*level, fresh(_guidA)).target.handle(), Handle {});
		expectSaveRefused(*level);
	}

	TEST_F(LevelCopies, UnknownComponentNeverMatchesAnUnnamedOne) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, invalid_actor_guid, PartTarget { _guidB, _componentB });
				writeHolder(actors_, _guidB, invalid_actor_guid, None, {}, invalid_component_guid);
			}
		);

		const auto level = copy(_guids);

		EXPECT_EQ(codes(_sink, "unresolved-reference"), 1uz);
		const auto b = actorByGuid(*level, fresh(_guidB));
		ASSERT_NE(b, nullptr);
		ASSERT_TRUE(b->getRootComponent().has_value());
		EXPECT_EQ(b->getRootComponent().value().guid(), invalid_component_guid);
		EXPECT_FALSE(holder(*level, fresh(_guidA)).part.get().has_value());
	}

	TEST_F(LevelCopies, LevelsOfOneTableReferToEachOther) {
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, _guidB); });
		writeLevel(_otherArchive, [&](auto& actors_) { writeHolder(actors_, _guidB, _guidA); });
		const auto originalA = loadExpectingSuccess(_archive, _sink);
		const auto originalB = loadExpectingSuccess(_otherArchive, _sink);
		_sink = {};

		auto first = make_root_like_level();
		auto second = make_root_like_level();
		const LevelSource sources[] { { _archive, "a", *first }, { _otherArchive, "b", *second } };
		ASSERT_TRUE(loadLevelCopies(sources, _guids, _sink).has_value());

		EXPECT_TRUE(_sink.items().empty());
		const auto a = actorByGuid(*first, fresh(_guidA));
		const auto b = actorByGuid(*second, fresh(_guidB));
		ASSERT_NE(a, nullptr);
		ASSERT_NE(b, nullptr);
		EXPECT_EQ(static_cast<ref<const RefHolderActor>>(*a).target.handle(), _registry.handleOf(*b));
		EXPECT_EQ(static_cast<ref<const RefHolderActor>>(*b).target.handle(), _registry.handleOf(*a));
	}

	TEST_F(LevelCopies, LaterLoadWithTheTableReachesEarlierCopies) {
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidB, invalid_actor_guid); });
		const auto first = copy(_guids);

		writeLevel(_otherArchive, [&](auto& actors_) { writeHolder(actors_, _guidA, _guidB); });
		auto second = make_root_like_level();
		const LevelSource sources[] { { _otherArchive, "b", *second } };
		ASSERT_TRUE(loadLevelCopies(sources, _guids, _sink).has_value());

		const auto b = actorByGuid(*first, fresh(_guidB));
		ASSERT_NE(b, nullptr);
		ASSERT_NE(actorByGuid(*second, fresh(_guidA)), nullptr);
		EXPECT_EQ(holder(*second, fresh(_guidA)).target.handle(), _registry.handleOf(*b));
	}

	TEST_F(LevelCopies, TwoTablesGiveIndependentCopies) {
		writePair();
		auto otherGuids = FreshGuids {};

		const auto first = copy(_guids);
		const auto second = copy(otherGuids);

		const auto otherA = otherGuids.find(_guidA).value();
		const auto otherB = otherGuids.find(_guidB).value();
		EXPECT_NE(otherA, fresh(_guidA));
		EXPECT_NE(otherGuids.find(_componentB).value(), _guids.find(_componentB).value());
		expectTarget(*first, fresh(_guidA), fresh(_guidB));
		expectTarget(*second, otherA, otherB);
	}

	TEST_F(LevelCopies, SameLevelTwiceWithOneTableIsRefused) {
		writePair();
		const auto first = copy(_guids);

		auto second = make_root_like_level();
		const LevelSource sources[] { { _archive, "t", *second } };
		EXPECT_FALSE(loadLevelCopies(sources, _guids, _sink).has_value());

		EXPECT_EQ(codes(_sink, "duplicate-identity"), 1uz);
		EXPECT_TRUE(second->getActors().empty());
		expectTarget(*first, fresh(_guidA), fresh(_guidB));
	}

	TEST_F(LevelCopies, RefusedLevelLeavesNoActorOfAnyLevel) {
		writePair();
		// The second level repeats an actor of the first.
		writeLevel(_otherArchive, [&](auto& actors_) { writeHolder(actors_, _guidB, invalid_actor_guid); });
		const auto live = _registry.debugLiveEntries(volatileDomain);

		auto first = make_root_like_level();
		auto second = make_root_like_level();
		const LevelSource sources[] { { _archive, "a", *first }, { _otherArchive, "b", *second } };
		const auto loaded = loadLevelCopies(sources, _guids, _sink);

		ASSERT_FALSE(loaded.has_value());
		EXPECT_FALSE(loaded.error().empty());
		EXPECT_EQ(codes(_sink, "duplicate-identity"), 1uz);
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
		EXPECT_TRUE(first->getActors().empty());
		EXPECT_TRUE(second->getActors().empty());
		EXPECT_FALSE(_registry.contains(fresh(_guidA)));
		EXPECT_EQ(_registry.debugLiveEntries(volatileDomain), live);
	}

	TEST_F(LevelCopies, RefusedFirstLevelKeepsTheSecondOut) {
		writeLevel(
			_archive,
			[&](auto& actors_) {
				writeHolder(actors_, _guidA, invalid_actor_guid);
				writeHolder(actors_, _guidA, invalid_actor_guid);
			}
		);
		writeLevel(_otherArchive, [&](auto& actors_) { writeHolder(actors_, _guidB, invalid_actor_guid); });

		auto first = make_root_like_level();
		auto second = make_root_like_level();
		const LevelSource sources[] { { _archive, "a", *first }, { _otherArchive, "b", *second } };
		EXPECT_FALSE(loadLevelCopies(sources, _guids, _sink).has_value());

		EXPECT_TRUE(first->getActors().empty());
		EXPECT_TRUE(second->getActors().empty());
		EXPECT_FALSE(_registry.contains(fresh(_guidB)));
	}

	TEST_F(LevelCopies, ComponentRepeatedInAnotherLevelIsRefused) {
		writeLevel(_archive, [&](auto& actors_) { writeHolder(actors_, _guidA, invalid_actor_guid, None, {}, _componentB); });
		writeLevel(
			_otherArchive,
			[&](auto& actors_) { writeHolder(actors_, _guidB, invalid_actor_guid, None, {}, _componentB); }
		);

		auto first = make_root_like_level();
		auto second = make_root_like_level();
		const LevelSource sources[] { { _archive, "a", *first }, { _otherArchive, "b", *second } };
		EXPECT_FALSE(loadLevelCopies(sources, _guids, _sink).has_value());

		EXPECT_EQ(codes(_sink, "duplicate-identity"), 1uz);
		EXPECT_TRUE(first->getActors().empty());
		EXPECT_TRUE(second->getActors().empty());
	}
}
