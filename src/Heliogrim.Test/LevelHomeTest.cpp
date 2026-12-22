#include "pch.h"

/**/

#include "MockScene.hpp"
#include "PostResolveTypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg;
using namespace hg::engine::acs;
using namespace hg::engine::core;
using namespace hg::engine::resource;
using namespace hg::engine::serialization;

namespace hg::test {
	namespace {
		using engine::core::Level;
		using engine::core::Universe;
		using HeliogrimApi::actorByGuid;
		using HeliogrimApi::RefHolderActor;
		using HeliogrimApi::RefHolderComponent;
		using HeliogrimApi::RefLinkActor;
		using HeliogrimApi::writeRefHolder;
		using HeliogrimApi::test_engine::MockScene;
		using HeliogrimApi::test_engine::RecordingContext;
		using HeliogrimApi::test_engine::SpawnEngine;

		[[nodiscard]] size_t componentCount(ref<const Level> level_) {
			size_t count = 0uz;
			for (const auto actor : level_.getActors()) {
				count += actor->getComponents().size();
			}
			return count;
		}

		[[nodiscard]] size_t codes(cref<engine::diag::CollectingSink> sink_, const StringView key_) {
			size_t count = 0uz;
			for (const auto& item : sink_.items()) {
				if (item.code() != nullptr && item.code()->key == key_) {
					++count;
				}
			}
			return count;
		}

		void expectSaveRefused(ref<const Level> level_) {
			const auto saved = checkSaveAllowed(level_);
			ASSERT_FALSE(saved.has_value());
			EXPECT_EQ(String { saved.error().front().code()->key }, "save-refused");
		}

		class LevelHome :
			public ::testing::Test {
		protected:
			LevelHome() {
				HeliogrimApi::registerPostResolveSchemes(*_engine);

				auto scene = make_uptr<MockScene>();
				_context = &scene->context;
				_universe = make_sptr<Universe>(::hg::move(scene), DenseSet<Arci<Level>> { make_root_like_level() });
			}

			~LevelHome() override {
				// Actors must leave the scene before their level destroys them.
				_universe->uncommitLevel(*_level);
				for (const auto id : _taken) {
					_registry.releaseDomain(id);
				}
			}

		protected:
			uptr<SpawnEngine> _engine = make_uptr<SpawnEngine>();
			ref<Registry> _registry = *::hg::engine::ActorModule::get()->getRegistry();
			sptr<Universe> _universe {};
			ptr<RecordingContext> _context = nullptr;
			Arci<Level> _level = make_root_like_level();
			Vector<DomainId> _taken {};

			BufferArchive _archive {};
			engine::diag::CollectingSink _sink {};

			const ActorGuid _guidA = generate_actor_guid();
			const ActorGuid _guidB = generate_actor_guid();

		protected:
			/* `write_` receives the actor record sequence of a level record. */
			void writeLevel(const auto& write_) {
				auto structured = StructuredArchive { _archive };
				auto root = structured.insertRootSlot().intoStruct();
				access::Structure<math::Bounding>::serialize(math::Bounding {}, root.insertStructSlot("bounding"));
				auto actors = root.insertRecordSlot(Symbols::Components).intoSeq();
				write_(actors);
			}

			static void writeHolder(auto& actors_, const ActorGuid self_, const ActorGuid target_) {
				auto actor = actors_.addRecordSlot().intoStruct();
				writeRefHolder(actor, self_, target_, None, {}, generate_component_guid());
			}

			/* A holds a ref to B; both carry one component. */
			void writePair() {
				writeLevel(
					[&](auto& actors_) {
						writeHolder(actors_, _guidA, _guidB);
						writeHolder(actors_, _guidB, invalid_actor_guid);
					}
				);
			}

			[[nodiscard]] Arci<Level> load(mref<Arci<Level>> into_ = nullptr) {
				_archive.seek(0);
				auto loaded = loadLevel(_archive, "t", _sink, ::hg::move(into_));
				EXPECT_TRUE(loaded.has_value());
				EXPECT_FALSE(_sink.hasErrors());
				return loaded.has_value() ? ::hg::move(loaded.value()) : make_root_like_level();
			}

			void expectTarget(ref<const Level> level_, const ActorGuid holder_, const ActorGuid target_) const {
				const auto holder = actorByGuid(level_, holder_);
				ASSERT_NE(holder, nullptr);
				ASSERT_NE(actorByGuid(level_, target_), nullptr);
				const auto target = static_cast<cref<RefHolderActor>>(*holder).target.get();
				ASSERT_TRUE(target.has_value());
				EXPECT_EQ(std::addressof(target.value()), std::addressof(*actorByGuid(level_, target_)));
			}

			void exhaustDomains() {
				for (auto id = _registry.acquireDomain(); id != volatileDomain; id = _registry.acquireDomain()) {
					_taken.push_back(id);
				}
			}
		};
	}

	TEST_F(LevelHome, AddActorStillRegisters) {
		_universe->commitLevel(*_level);

		const auto added = _level->addActor(VolatileActor<> { CreateActor<RefLinkActor>() });

		ASSERT_NE(added, nullptr);
		ASSERT_GT(componentCount(*_level), 0uz);
		EXPECT_EQ(_context->adds, componentCount(*_level));
	}

	TEST_F(LevelHome, PublishActorsRegistersEach) {
		const auto first = _level->addActor(VolatileActor<> { CreateActor<RefLinkActor>() });
		const auto second = _level->addActor(VolatileActor<> { CreateActor<RefLinkActor>() });
		ASSERT_NE(first, nullptr);
		ASSERT_NE(second, nullptr);
		const auto actors = std::array<ptr<Actor>, 3uz> { first, nullptr, second };

		_universe->publishActors(actors);

		EXPECT_EQ(_context->adds, componentCount(*_level));
		EXPECT_EQ(_context->live.size(), componentCount(*_level));
	}

	TEST_F(LevelHome, LoadRunsPassAfterHome) {
		writePair();

		const auto level = load();

		expectTarget(*level, _guidA, _guidB);
		EXPECT_FALSE(level->carriesUnknownData());
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
	}

	TEST_F(LevelHome, SkippedRecordKeepsOwnerCursor) {
		writeLevel(
			[&](auto& actors_) {
				actors_.addRecordSlot().intoStruct().template insertSlot<u64>(Symbols::Type) << 0x7E57'0000'0000'00FFuLL;
				writeHolder(actors_, _guidA, _guidB);
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);

		const auto level = load();

		expectTarget(*level, _guidA, _guidB);
	}

	TEST_F(LevelHome, LoadIntoUniverseLevelPublishesOnce) {
		writePair();
		_universe->commitLevel(*_level);

		const auto level = load(Arci<Level> { _level });

		expectTarget(*level, _guidA, _guidB);
		ASSERT_EQ(componentCount(*level), 2uz);
		EXPECT_EQ(_context->adds, 2uz);
		EXPECT_EQ(_context->live.size(), 2uz);
	}

	TEST_F(LevelHome, FailedRecordDropsItsPendingRefs) {
		// The first holder record reads completely, so its refs are pending, and only then fails.
		static bool failNext;
		failNext = true;
		_engine->_serialization->addActorScheme(
			RefHolderActor::typeId,
			ActorFnSet {
				.serialize = nullptr,
				.deserialize = [](ref<const RecordScopedSlot> slot_, nmpt<Registry> registry_) -> ptr<Actor> {
					auto* const actor = static_cast<ptr<Actor>>(
						access::Structure<RefHolderActor>::deserialize(slot_, registry_)
					);
					if (not std::exchange(failNext, false)) {
						return actor;
					}

					const VolatileActor<> dropped { static_cast<ptr<Actor>>(actor) };
					return nullptr;
				},
				.findDanglingRef = nullptr
			}
		);
		writeLevel(
			[&](auto& actors_) {
				// Would set the unset ref of `_guidA`, which gets the same owner index.
				writeHolder(actors_, generate_actor_guid(), _guidB);
				writeHolder(actors_, _guidA, invalid_actor_guid);
				writeHolder(actors_, _guidB, _guidA);
			}
		);

		const auto level = load();

		ASSERT_EQ(level->getActors().size(), 2uz);
		const auto holder = HeliogrimApi::actorByGuid(*level, _guidA);
		ASSERT_NE(holder, nullptr);
		EXPECT_FALSE(static_cast<cref<RefHolderActor>>(*holder).target.get().has_value());
		expectTarget(*level, _guidB, _guidA);
		EXPECT_TRUE(level->carriesUnknownData());
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
	}

	TEST_F(LevelHome, HomeFailureMarksLevel) {
		writePair();
		exhaustDomains();

		const auto level = load();

		EXPECT_TRUE(level->getActors().empty());
		EXPECT_TRUE(level->carriesUnknownData());
		EXPECT_EQ(codes(_sink, "unresolved-reference"), 0uz);
	}

	TEST_F(LevelHome, HomeFailureInUniverseLevelDoesNotPublish) {
		writePair();
		_universe->commitLevel(*_level);
		exhaustDomains();

		const auto level = load(Arci<Level> { _level });

		EXPECT_TRUE(level->carriesUnknownData());
		EXPECT_EQ(_context->adds, 0uz);
	}

	TEST_F(LevelHome, DanglingRefRefusesSave) {
		writePair();
		const auto level = load();
		ASSERT_TRUE(checkSaveAllowed(*level).has_value());

		ASSERT_TRUE(level->destroyActor(actorByGuid(*level, _guidB)));

		expectSaveRefused(*level);
		const auto saved = checkSaveAllowed(*level);
		ASSERT_FALSE(saved.has_value());
		const auto note = "level " + encodeGuid4228(level->guid()) + " / actor " + encodeGuid4228(_guidA)
			+ " / target: target is gone";
		EXPECT_TRUE(std::ranges::contains(saved.error().front().notes(), note));
	}

	TEST_F(LevelHome, DanglingComponentRefRefusesSave) {
		writeLevel(
			[&](auto& actors_) {
				{
					auto actor = actors_.addRecordSlot().intoStruct();
					actor.template insertSlot<u64>(Symbols::Type) << hg::Actor::typeId.data;
					insert_named_guid_slot<ActorGuid>(actor, Symbols::Guid, _guidA);
					auto components = actor.insertRecordSlot(Symbols::Components).intoSeq();
					auto component = components.addRecordSlot().intoStruct();
					component.template insertSlot<u64>(Symbols::Type) << RefHolderComponent::typeId.data;
					insert_named_guid_slot<ComponentGuid>(component, Symbols::Guid, generate_component_guid());
					component.template insertSlot<s8>(Symbols::Parent) << s8 { -1 };
					insert_named_guid_slot<ActorGuid>(component, "peer", _guidB);
				}
				writeHolder(actors_, _guidB, invalid_actor_guid);
			}
		);
		const auto level = load();
		ASSERT_TRUE(checkSaveAllowed(*level).has_value());

		ASSERT_TRUE(level->destroyActor(actorByGuid(*level, _guidB)));

		expectSaveRefused(*level);
	}
}
