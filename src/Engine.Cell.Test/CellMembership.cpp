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
	namespace {
		constexpr auto cave = LayerId { 1u };
	}

	class CellMembership : public ::testing::Test {
	protected:
		static inline uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
		Arci<core::Level> _level;
		uptr<core::Universe> _universe;
		test::FakeStepClock _clock;
		uptr<test::FakeCellBackend> _backend;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

		void SetUp() override {
			_level = Arci<core::Level>::create(generate_level_guid());

			DenseSet<Arci<core::Level>> levels {};
			levels.insert(make_root_like_level());
			_universe = make_uptr<core::Universe>(make_uptr<test::StubScene>(), std::move(levels));
			_universe->addLevel(clone(_level));
			_universe->applyLevelChanges();

			_backend = make_uptr<test::FakeCellBackend>(_clock);
			auto manifest = CellManifest {};
			std::ignore = manifest.addLayer(LayerDesc { cave, "cave", -512.F, -16.F });
			for (const auto layer : { surfaceLayer, cave }) {
				manifest.upsert(rowOf(keyOf(0, 0, layer), _level->guid()));
				manifest.upsert(rowOf(keyOf(1, 0, layer), _level->guid()));
			}
			cellStreaming().setManifest(std::move(manifest));
			cellStreaming().setBackend(*_backend);
		}

		void TearDown() override {
			_universe.reset();
			_backend.reset();
			_level = {};
		}

		[[nodiscard]] ref<CellStreaming> cellStreaming() const {
			return _universe->getCellStreaming();
		}

		[[nodiscard]] static acs::Handle handleOf(ref<const Actor> actor_) {
			return ActorModule::get()->getRegistry()->handleOf(actor_);
		}

		[[nodiscard]] bool stepUntil(const CellKey key_, const CellState state_) const {
			for (auto i = 0u; i < 500u; ++i) {
				if (cellStreaming().state(key_) == state_) {
					return true;
				}

				cellStreaming().step();
			}
			return cellStreaming().state(key_) == state_;
		}

		[[nodiscard]] ptr<Actor> spawn(const CellKey key_, const f32 x_, const f32 y_ = 0.F) const {
			auto actor = CreateActor();
			ref<HierarchyComponent> root = actor->addComponent<HierarchyComponent>().value();

			auto next = root.getLocalTransform();
			next.setLocation(math::Location { x_, y_, 0.F });
			root.setLocalTransform(next);

			return cellStreaming().addMember(key_, std::move(actor));
		}

		static void place(const nmpt<Actor> actor_, const f32 x_, const f32 y_ = 0.F) {
			ref<HierarchyComponent> root = actor_->getRootComponent().value();

			auto next = root.getLocalTransform();
			next.setLocation(math::Location { x_, y_, 0.F });
			root.setLocalTransform(next);
		}

		void activate(const CellKey key_) const {
			cellStreaming().pin(key_);
			ASSERT_TRUE(stepUntil(key_, CellState::eActive));
		}
	};

	TEST_F(CellMembership, CrossingIntoActiveCellMovesOwnership) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto changes = Vector<std::pair<CellKey, CellKey>> {};
		const auto listener = [&](nmpt<Actor>, const CellKey from_, const CellKey to_) {
			changes.emplace_back(from_, to_);
		};
		cellStreaming().onOwnershipChange(listener);

		auto* const actor = spawn(a, 122.F);
		const auto before = handleOf(*actor);
		cellStreaming().step();
		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);

		place(actor, 137.F);
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), b);
		EXPECT_EQ(handleOf(*actor).uid(), before.uid());
		EXPECT_EQ(handleOf(*actor).domain(), before.domain());
		ASSERT_EQ(changes.size(), 1uz);
		EXPECT_EQ(changes.front().first, a);
		EXPECT_EQ(changes.front().second, b);
		EXPECT_EQ(cellStreaming().members(b).size(), 1uz);
		EXPECT_TRUE(cellStreaming().members(a).empty());
	}

	TEST_F(CellMembership, WithinMarginNoChange) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto* const actor = spawn(a, 134.F);
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);
	}

	TEST_F(CellMembership, TargetNotActiveKeepsOldOwner) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		std::ignore = cellStreaming().addSource(
			StreamingSource { test::at(256.0, 0.0, 0.0), 32.0, 0.0, StreamTarget::eLoaded, 0u }
		);
		ASSERT_TRUE(stepUntil(b, CellState::eLoadedInactive));

		auto* const actor = spawn(a, 137.F);
		cellStreaming().step();
		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);

		cellStreaming().unpin(a);
		ASSERT_TRUE(stepUntil(a, CellState::eUnloaded));
		EXPECT_TRUE(cellStreaming().members(a).empty());
		EXPECT_TRUE(cellStreaming().members(b).empty());
	}

	TEST_F(CellMembership, ChildrenFollowRoot) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto* const actor = spawn(a, 122.F);
		auto& root = actor->getRootComponent().value();
		auto* const first = &actor->addComponent<HierarchyComponent>({ .parent = Some(root) }).value();
		auto* const second = &actor->addComponent<HierarchyComponent>({ .parent = Some(root) }).value();

		auto firstNext = first->getLocalTransform();
		firstNext.setLocation(math::Location { -20.F, 0.F, 0.F });
		first->setLocalTransform(firstNext);

		auto secondNext = second->getLocalTransform();
		secondNext.setLocation(math::Location { -30.F, 0.F, 0.F });
		second->setLocalTransform(secondNext);

		place(actor, 137.F);
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), b);
		for (const auto* const component : { &root, first, second }) {
			ASSERT_NE(component->getRootActor(), nullptr);
			EXPECT_EQ(cellStreaming().cellOf(*component->getRootActor()).value_or(CellKey {}), b);
		}
	}

	TEST_F(CellMembership, DirtyCellIsNeverUnloaded) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto* const actor = spawn(a, 0.F);
		place(actor, 256.F);
		ASSERT_EQ(cellStreaming().moveMemberForEditor(actor, b), EditorMove::eMoved);

		cellStreaming().unpin(a);
		cellStreaming().unpin(b);
		for (auto i = 0u; i < 200u; ++i) {
			cellStreaming().step();
		}

		EXPECT_EQ(cellStreaming().state(a), CellState::eActive);
		EXPECT_EQ(cellStreaming().state(b), CellState::eActive);
		EXPECT_EQ(cellStreaming().members(b).size(), 1uz);
	}

	TEST_F(CellMembership, EditorMoveMarksBothDirty) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto* const actor = spawn(a, 0.F);
		place(actor, 256.F);
		EXPECT_EQ(cellStreaming().moveMemberForEditor(actor, b), EditorMove::eMoved);

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), b);
		EXPECT_EQ(cellStreaming().dirty().size(), 2uz);
		EXPECT_TRUE(cellStreaming().dirty().contains(a));
		EXPECT_TRUE(cellStreaming().dirty().contains(b));
	}

	TEST_F(CellMembership, EditorMoveIntoUnloadedPinsTarget) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		ASSERT_EQ(cellStreaming().state(b), CellState::eUnloaded);

		auto* const actor = spawn(a, 0.F);
		place(actor, 256.F);
		EXPECT_EQ(cellStreaming().moveMemberForEditor(actor, b), EditorMove::ePending);
		EXPECT_TRUE(cellStreaming().dirty().empty());
		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);

		/* The move's pin is its own: a user unpin does not drop the move. */
		cellStreaming().unpin(b);
		cellStreaming().step();
		EXPECT_NE(cellStreaming().state(b), CellState::eUnloaded);

		while (cellStreaming().state(b) != CellState::eActive) {
			EXPECT_TRUE(cellStreaming().dirty().empty());
			ASSERT_TRUE(stepUntil(b, CellState::eActive));
		}
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), b);
		EXPECT_EQ(cellStreaming().dirty().size(), 2uz);
		EXPECT_TRUE(cellStreaming().dirty().contains(a));
		EXPECT_TRUE(cellStreaming().dirty().contains(b));
	}

	TEST_F(CellMembership, EditorMoveIntoRowlessCellLands) {
		const auto a = keyOf(0, 0);
		const auto rowless = keyOf(2, 0);
		activate(a);
		ASSERT_FALSE(cellStreaming().manifest().row(rowless).has_value());

		auto* const actor = spawn(a, 0.F);
		place(actor, 512.F);
		EXPECT_EQ(cellStreaming().moveMemberForEditor(actor, rowless), EditorMove::ePending);
		ASSERT_TRUE(stepUntil(rowless, CellState::eActive));
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), rowless);
		EXPECT_TRUE(cellStreaming().dirty().contains(a));
		EXPECT_TRUE(cellStreaming().dirty().contains(rowless));
		EXPECT_EQ(cellStreaming().members(rowless).size(), 1uz);
	}

	TEST_F(CellMembership, EditorMoveOutsideMarginRejected) {
		const auto a = keyOf(0, 0);
		const auto b = keyOf(1, 0);
		activate(a);
		activate(b);

		auto* const actor = spawn(a, 0.F);
		EXPECT_EQ(cellStreaming().moveMemberForEditor(actor, b), EditorMove::eRejected);
		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);
		EXPECT_TRUE(cellStreaming().dirty().empty());
	}

	TEST_F(CellMembership, LayerStickinessForOwnership) {
		const auto a = keyOf(0, 0, cave);
		const auto b = keyOf(1, 0, cave);
		activate(a);
		activate(b);
		activate(keyOf(1, 0));

		auto* const actor = spawn(a, 122.F, -100.F);
		cellStreaming().step();
		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), a);

		// Above the cave band (max -16) but within the layer margin: the cave layer sticks.
		place(actor, 137.F, -14.F);
		cellStreaming().step();

		EXPECT_EQ(cellStreaming().cellOf(*actor).value_or(CellKey {}), b);
	}
}
