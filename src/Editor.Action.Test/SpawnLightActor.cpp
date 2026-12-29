#include "pch.h"

/**/

#include <Heliogrim/Heliogrim.hpp>
#include <Heliogrim/HeliogrimStatic.hpp>
#include <Heliogrim.Test/MockScene.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>

#include "EditFrames.hpp"

import Editor.Action;
import Editor.Scene.Actions;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg::editor;
using namespace hg::editor::scene::actions;
using namespace hg;

namespace EditorAction {
	namespace {
		class SessionEngine final :
			public HeliogrimApi::test_engine::SpawnEngine {
		public:
			mutable engine::core::Session session;

			[[nodiscard]] nmpt<engine::core::Session> getSessionOf() const noexcept {
				return &session;
			}
		};

		[[nodiscard]] SpawnLightActor makeSpawn() {
			return SpawnLightActor {
				math::Location { 1.F, 2.F, 3.F },
				SpawnLightActorOptions { SpawnDirectionalLightActorOptions { math::fvec3 { 1.F }, math::Rotator {} } }
			};
		}
	}

	class SpawnLight :
		public ::testing::Test {
	protected:
		Arci<engine::core::Level> _level;
		ptr<HeliogrimApi::test_engine::RecordingContext> _context = nullptr;

		void SetUp() override {
			HeliogrimStatic::useEngine<SessionEngine>();
			HeliogrimStatic::useSessionGetter<SessionEngine>(&SessionEngine::getSessionOf);
			Heliogrim::instantiate();

			_level = engine::core::make_root_like_level();
			auto scene = make_uptr<HeliogrimApi::test_engine::MockScene>();
			_context = &scene->context;

			auto universe = make_sptr<engine::core::Universe>(std::move(scene), DenseSet<Arci<engine::core::Level>> { _level });
			universe->commitLevel(*_level);
			setUniverse(std::move(universe));
		}

		void TearDown() override {
			setUniverse(nullptr);
			_level = {};
			Heliogrim::destroy();
		}

		static void setUniverse(mref<SharedPtr<engine::core::Universe>> universe_) {
			GetSession().unwrap()->getUniverseContext().setCurrentUniverse(std::move(universe_));
		}
	};

	TEST_F(SpawnLight, UndoRemovesTheSpawnedActor) {
		auto frames = test::EditFrames {};
		auto spawn = makeSpawn();

		frames.run(
			[&] {
				EXPECT_TRUE(spawn.apply().has_value());
				ASSERT_EQ(_level->getActors().size(), 1uz);
				EXPECT_FALSE(_context->live.empty());

				const auto location = _level->getActors().front()->getRootComponent()->getUniverseLocation().into();
				EXPECT_EQ(location.x, 1.F);
				EXPECT_EQ(location.y, 2.F);
				EXPECT_EQ(location.z, 3.F);

				EXPECT_TRUE(spawn.undo().has_value());
				EXPECT_TRUE(_level->getActors().empty());
				EXPECT_TRUE(_context->live.empty());
			}
		);
	}

	TEST_F(SpawnLight, FailsInARemovedUniverse) {
		GetUniverse().unwrap()->teardown();
		auto frames = test::EditFrames {};
		auto spawn = makeSpawn();

		frames.run(
			[&] {
				const auto result = spawn.apply();
				ASSERT_FALSE(result.has_value());
				EXPECT_STREQ(result.error().what(), "The root level cannot take the actor.");
				EXPECT_TRUE(spawn.revoke().has_value());
			}
		);
	}

	TEST_F(SpawnLight, FailsWithoutAUniverse) {
		setUniverse(nullptr);
		auto frames = test::EditFrames {};
		auto spawn = makeSpawn();

		frames.run(
			[&] {
				const auto result = spawn.apply();
				ASSERT_FALSE(result.has_value());
				EXPECT_STREQ(result.error().what(), "There is no universe to spawn the actor in.");
			}
		);
	}

	TEST_F(SpawnLight, RefusedUndoKeepsTheActor) {
		auto frames = test::EditFrames {};
		auto spawn = makeSpawn();

		frames.run(
			[&] {
				EXPECT_TRUE(spawn.apply().has_value());
				frames.stopManager();

				EXPECT_FALSE(spawn.undo().has_value());
				// An undo that had forgotten its actor would succeed here.
				EXPECT_FALSE(spawn.undo().has_value());
				EXPECT_EQ(_level->getActors().size(), 1uz);
			}
		);
	}

	TEST_F(SpawnLight, RefusedAfterTheManagerStopped) {
		auto frames = test::EditFrames {};
		auto spawn = makeSpawn();

		frames.run(
			[&] {
				frames.stopManager();

				// A spawn that changed the level on its own task would succeed here.
				EXPECT_FALSE(spawn.apply().has_value());
				EXPECT_TRUE(_level->getActors().empty());
			}
		);
	}

	TEST_F(SpawnLight, ClaimsTheRootLevelForWriting) {
		auto claims = Vector<ActionClaim> {};

		makeSpawn().claims(claims);

		ASSERT_EQ(claims.size(), 1uz);
		EXPECT_EQ(claims.front().key, reinterpret_cast<std::uintptr_t>(_level.get()));
		EXPECT_EQ(claims.front().mode, ResourceAccessMode::eReadWrite);
	}

	TEST_F(SpawnLight, ClaimsNothingWithoutAUniverse) {
		setUniverse(nullptr);
		auto claims = Vector<ActionClaim> {};

		makeSpawn().claims(claims);

		EXPECT_TRUE(claims.empty());
	}
}
