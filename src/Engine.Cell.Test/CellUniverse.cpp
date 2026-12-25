#include "pch.h"

/**/

#include "CellFixtures.hpp"
#include <Heliogrim.Test/SpawnEngine.hpp>

import Engine.ACS;
import Engine.Cell;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Scene;
import Heliogrim.Actors;

using namespace hg::engine::cell;
using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		class StubRegisterContext final :
			public IComponentRegisterContext {
		public:
			void add(ptr<HierarchyComponent>) override {}

			void add(ref<const ComponentHierarchy>) override {}

			void remove(ptr<HierarchyComponent>) override {}

			void remove(ref<const ComponentHierarchy>) override {}
		};

		class StubScene final :
			public scene::SceneBase {
		public:
			void prepare() override {}

			void cleanup() override {}

			void broadcast(scene::SceneBroadcastFlags) override {}

			void update(scene::SceneUpdateFlags) override {}

			void postprocess(scene::ScenePostProcessFlags) override {}

			bool add(const ptr<SceneComponent>) override { return false; }

			bool remove(const ptr<const SceneComponent>) override { return false; }

			nmpt<IComponentRegisterContext> registerContext() noexcept override { return &_ctx; }

			bool hasSceneSystem(const ptr<const MetaClass>) const noexcept override { return false; }

			nmpt<scene::SceneSystemBase> getSceneSystem(size_t) const noexcept override { return nullptr; }

			nmpt<scene::SceneSystemBase> getSceneSystem(const ptr<const MetaClass>) const noexcept override {
				return nullptr;
			}

		private:
			StubRegisterContext _ctx;
		};

		[[nodiscard]] ManifestRow rowOf(const s32 x_, const s32 z_, ref<const core::Level> level_) {
			return ManifestRow {
				.key = CellKey { CellCoord { x_, z_ }, surfaceLayer },
				.level = level_.guid(),
				.locator = "cell.bin",
				.packageBytes = 1uLL,
				.actorCount = 0u,
				.yMin = 0.F,
				.yMax = 1.F
			};
		}

		[[nodiscard]] CellKey keyOf(const s32 x_, const s32 z_) {
			return CellKey { CellCoord { x_, z_ }, surfaceLayer };
		}
	}

	class CellUniverse : public ::testing::Test {
	protected:
		uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
		Arci<core::Level> _a;
		Arci<core::Level> _b;
		uptr<core::Universe> _universe;

		void SetUp() override {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			_a = Arci<core::Level>::create(generate_level_guid());
			_b = Arci<core::Level>::create(generate_level_guid());

			DenseSet<Arci<core::Level>> levels {};
			levels.insert(make_root_like_level());
			_universe = make_uptr<core::Universe>(make_uptr<StubScene>(), std::move(levels));
			_universe->addLevel(clone(_a));
			_universe->addLevel(clone(_b));
		}

		void TearDown() override {
			_universe.reset();
			_b = {};
			_a = {};
			_engine.reset();
		}

		[[nodiscard]] nmpt<acs::Registry> registry() const {
			return ActorModule::get()->getRegistry();
		}

		[[nodiscard]] CellManifest manifest() {
			CellManifest m {};
			m.upsert(rowOf(0, 0, *_a));
			m.upsert(rowOf(1, 0, *_a));
			m.upsert(rowOf(0, 1, *_b));
			return m;
		}
	};

	TEST_F(CellUniverse, UniverseOwnsCellStreaming) {
		EXPECT_EQ(_universe->getCellStreaming().leafSize(), 256.0);
		EXPECT_FALSE(_universe->getCellStreaming().index().node(0, CellCoord { 0, 0 }).has_value());
	}

	TEST_F(CellUniverse, LevelCellsRebuiltFromManifest) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		EXPECT_EQ(_universe->getCellStreaming().cellsOf(*_a).size(), 2uz);
		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*_a).contains(keyOf(0, 0)));
		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*_a).contains(keyOf(1, 0)));
		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*_b).contains(keyOf(0, 1)));

		CellManifest moved {};
		moved.upsert(rowOf(0, 0, *_a));
		moved.upsert(rowOf(1, 0, *_b));
		moved.upsert(rowOf(0, 1, *_b));
		cellStreaming.setManifest(std::move(moved));

		EXPECT_EQ(_universe->getCellStreaming().cellsOf(*_a).size(), 1uz);
		EXPECT_EQ(_universe->getCellStreaming().cellsOf(*_b).size(), 2uz);
	}

	TEST_F(CellUniverse, CellMembersLiveInCellHintNotLevel) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		auto* first = cellStreaming.addMember(keyOf(0, 0), CreateActor());
		auto* second = cellStreaming.addMember(keyOf(0, 0), CreateActor());
		auto* third = cellStreaming.addMember(keyOf(1, 0), CreateActor());
		ASSERT_NE(first, nullptr);
		ASSERT_NE(second, nullptr);
		ASSERT_NE(third, nullptr);

		const auto hintA = cellStreaming.hintOf(keyOf(0, 0));
		const auto hintB = cellStreaming.hintOf(keyOf(1, 0));
		EXPECT_NE(hintA, hintB);
		EXPECT_NE(hintA, _a->domain());
		EXPECT_NE(hintB, _a->domain());
		EXPECT_EQ(registry()->handleOf(*first).domain(), hintA);
		EXPECT_EQ(registry()->handleOf(*third).domain(), hintB);
		EXPECT_TRUE(_a->getActors().empty());
		EXPECT_EQ(cellStreaming.members(keyOf(0, 0)).size(), 2uz);
	}

	TEST_F(CellUniverse, LevelDestroyActorFindsCellMember) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		auto* actor = cellStreaming.addMember(keyOf(0, 0), CreateActor());
		ASSERT_NE(actor, nullptr);
		const auto hint = cellStreaming.hintOf(keyOf(0, 0));
		EXPECT_EQ(actor->getLevel().address(), _a.get());
		EXPECT_TRUE(cellStreaming.cellOf(*actor).has_value());

		EXPECT_TRUE(_a->destroyActor(actor));
		EXPECT_TRUE(cellStreaming.members(keyOf(0, 0)).empty());
		EXPECT_EQ(registry()->debugLiveEntries(hint), 0uz);
	}

	TEST_F(CellUniverse, DestroyActorUnknownReturnsFalse) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		DenseSet<Arci<core::Level>> levels {};
		levels.insert(make_root_like_level());
		auto other = make_uptr<core::Universe>(make_uptr<StubScene>(), std::move(levels));
		auto* foreign = other->getRootLevel()->addActor(CreateActor());
		ASSERT_NE(foreign, nullptr);

		EXPECT_FALSE(_a->destroyActor(foreign));
		EXPECT_EQ(other->getRootLevel()->getActors().size(), 1uz);

		// A cell member of level B is not destroyable through level A.
		auto* member = cellStreaming.addMember(keyOf(0, 1), CreateActor());
		ASSERT_NE(member, nullptr);
		EXPECT_FALSE(_a->destroyActor(member));
		EXPECT_EQ(cellStreaming.members(keyOf(0, 1)).size(), 1uz);
	}

	TEST_F(CellUniverse, RemoveLevelDestroysItsCellMembers) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		auto* gone = cellStreaming.addMember(keyOf(0, 1), CreateActor());
		auto* kept = cellStreaming.addMember(keyOf(0, 0), CreateActor());
		ASSERT_NE(gone, nullptr);
		ASSERT_NE(kept, nullptr);
		const auto hint = cellStreaming.hintOf(keyOf(0, 1));

		_universe->removeLevel(_b);

		EXPECT_TRUE(cellStreaming.members(keyOf(0, 1)).empty());
		EXPECT_EQ(registry()->debugLiveEntries(hint), 0uz);
		EXPECT_EQ(cellStreaming.members(keyOf(0, 0)).size(), 1uz);
	}

	TEST_F(CellUniverse, AddedLevelReceivesCurrentCells) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		auto late = Arci<core::Level>::create(generate_level_guid());
		CellManifest m = manifest();
		m.upsert(rowOf(5, 5, *late));
		cellStreaming.setManifest(std::move(m));
		_universe->addLevel(clone(late));

		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*late).contains(keyOf(5, 5)));
	}

	TEST_F(CellUniverse, DestroyCellStreamingCancelsInFlightLoads) {
		auto clock = test::FakeStepClock {};
		auto backend = test::FakeCellBackend { clock };
		backend.loadLatency = 1000u;

		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());
		cellStreaming.setBackend(backend);
		cellStreaming.pin(keyOf(0, 0));
		cellStreaming.pin(keyOf(1, 0));
		for (auto i = 0; i < 4; ++i) {
			cellStreaming.step();
		}
		ASSERT_FALSE(backend.beginSlots.empty());
		ASSERT_TRUE(backend.cancels.empty());

		_universe.reset();
		EXPECT_EQ(backend.cancels.size(), backend.beginSlots.size());
	}

	TEST_F(CellUniverse, NoManifestLevelBehavesAsToday) {
		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*_a).empty());
		EXPECT_TRUE(_universe->getCellStreaming().cellsOf(*_universe->getRootLevel()).empty());

		auto* actor = _a->addActor(CreateActor());
		ASSERT_NE(actor, nullptr);
		EXPECT_EQ(_a->getActors().size(), 1uz);
		EXPECT_TRUE(_a->destroyActor(actor));
	}
}
