#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

#include "CellRows.hpp"
#include "FakeStreaming.hpp"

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
			_universe = make_uptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
			_universe->addLevel(clone(_a));
			_universe->addLevel(clone(_b));
			_universe->applyLevelChanges();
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
			m.upsert(rowOf(keyOf(0, 0), _a->guid()));
			m.upsert(rowOf(keyOf(1, 0), _a->guid()));
			m.upsert(rowOf(keyOf(0, 1), _b->guid()));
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

		EXPECT_EQ(cellStreaming.cellsOf(*_a).size(), 2uz);
		EXPECT_TRUE(cellStreaming.cellsOf(*_a).contains(keyOf(0, 0)));
		EXPECT_TRUE(cellStreaming.cellsOf(*_a).contains(keyOf(1, 0)));
		EXPECT_TRUE(cellStreaming.cellsOf(*_b).contains(keyOf(0, 1)));

		CellManifest moved {};
		moved.upsert(rowOf(keyOf(0, 0), _a->guid()));
		moved.upsert(rowOf(keyOf(1, 0), _b->guid()));
		moved.upsert(rowOf(keyOf(0, 1), _b->guid()));
		cellStreaming.setManifest(std::move(moved));

		EXPECT_EQ(cellStreaming.cellsOf(*_a).size(), 1uz);
		EXPECT_EQ(cellStreaming.cellsOf(*_b).size(), 2uz);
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
		auto other = make_uptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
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
		_universe->applyLevelChanges();

		EXPECT_TRUE(cellStreaming.members(keyOf(0, 1)).empty());
		EXPECT_EQ(registry()->debugLiveEntries(hint), 0uz);
		EXPECT_EQ(cellStreaming.members(keyOf(0, 0)).size(), 1uz);
	}

	TEST_F(CellUniverse, AddedLevelReceivesCurrentCells) {
		auto& cellStreaming = _universe->getCellStreaming();
		cellStreaming.setManifest(manifest());

		auto late = Arci<core::Level>::create(generate_level_guid());
		CellManifest m = manifest();
		m.upsert(rowOf(keyOf(5, 5), late->guid()));
		cellStreaming.setManifest(std::move(m));
		_universe->addLevel(clone(late));
		_universe->applyLevelChanges();

		EXPECT_TRUE(cellStreaming.cellsOf(*late).contains(keyOf(5, 5)));
	}

	TEST_F(CellUniverse, LevelChangesWaitForApplyAndKeepOrder) {
		auto late = Arci<core::Level>::create(generate_level_guid());
		const auto has = [this](ref<const Arci<core::Level>> level_) {
			return std::ranges::find(_universe->getLevels(), level_) != _universe->getLevels().end();
		};

		_universe->addLevel(clone(late));
		_universe->removeLevel(late);
		_universe->removeLevel(_b);

		EXPECT_FALSE(has(late));
		EXPECT_TRUE(has(_b));
		EXPECT_EQ(_universe->getLevels().size(), 3uz);

		/* Applied out of order, the remove would precede the add and leave the late level behind. */
		_universe->applyLevelChanges();

		EXPECT_FALSE(has(late));
		EXPECT_FALSE(has(_b));
		EXPECT_EQ(_universe->getLevels().size(), 2uz);
	}

	TEST_F(CellUniverse, RemovingRootLevelIsRejectedAtTheCall) {
		const auto root = clone(*std::ranges::find_if(_universe->getLevels(), [this](const auto& level_) {
			return level_.get() == _universe->getRootLevel().get();
		}));

		EXPECT_FALSE(_universe->removeLevel(root));
		_universe->applyLevelChanges();

		EXPECT_EQ(_universe->getLevels().size(), 3uz);
	}

	TEST_F(CellUniverse, DuplicateAddAndUnheldRemoveAreNoOps) {
		/* A cleared owner stays cleared only if the duplicate add does not commit the level again. */
		_a->setOwnerUniverse(None);
		_universe->addLevel(clone(_a));
		_universe->applyLevelChanges();

		EXPECT_EQ(_universe->getLevels().size(), 3uz);
		EXPECT_FALSE(_a->getUniverse().has_value());

		DenseSet<Arci<core::Level>> levels {};
		levels.insert(make_root_like_level());
		auto other = make_uptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
		auto foreign = Arci<core::Level>::create(generate_level_guid());
		other->addLevel(clone(foreign));
		other->applyLevelChanges();

		EXPECT_TRUE(_universe->removeLevel(foreign));
		_universe->applyLevelChanges();

		EXPECT_EQ(_universe->getLevels().size(), 3uz);
		EXPECT_TRUE(foreign->getUniverse().has_value());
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
