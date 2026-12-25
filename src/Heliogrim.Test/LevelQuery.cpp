#include "pch.h"

/**/

#include <Heliogrim/Heliogrim.hpp>
#include <Heliogrim/HeliogrimStatic.hpp>
#include <Heliogrim/Universe/Level.hpp>
#include <Heliogrim/Universe/Universe.hpp>

#include "SpawnEngine.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Scene.Game;

using namespace hg;

namespace hg::test {
	namespace {
		/* Engine whose session owns the "active" universe returned by hg::GetUniverse(). */
		class SessionEngine final :
			public HeliogrimApi::test_engine::SpawnEngine {
		public:
			mutable engine::core::Session session;

			[[nodiscard]] nmpt<engine::core::Session> getSessionOf() const noexcept {
				return &session;
			}
		};

		[[nodiscard]] bool contains(ref<const Vector<Level>> levels_, ref<const Arci<engine::core::Level>> level_) {
			return std::ranges::any_of(
				levels_,
				[&](ref<const Level> level) { return level.unwrap().get() == level_.get(); }
			);
		}
	}

	class LevelQuery : public ::testing::Test {
	protected:
		SharedPtr<engine::core::Universe> _u1;
		SharedPtr<engine::core::Universe> _u2;
		Arci<engine::core::Level> _l1;
		Arci<engine::core::Level> _l2;

		static SharedPtr<engine::core::Universe> makeUniverse(ref<const Arci<engine::core::Level>> level_) {
			auto universe = make_sptr<engine::core::Universe>(
				make_uptr<engine::scene::GameScene>(),
				DenseSet<Arci<engine::core::Level>> { engine::core::make_root_like_level() }
			);
			level_->setBounding(math::Bounding { math::vec3_zero, math::vec3 { 10.F, 10.F, 10.F } });
			universe->addLevel(clone(level_));
			universe->applyLevelChanges();
			return universe;
		}

		void SetUp() override {
			HeliogrimStatic::useEngine<SessionEngine>();
			HeliogrimStatic::useSessionGetter<SessionEngine>(&SessionEngine::getSessionOf);
			Heliogrim::instantiate();

			_l1 = Arci<engine::core::Level>::create(generate_level_guid());
			_l2 = Arci<engine::core::Level>::create(generate_level_guid());
			_u1 = makeUniverse(_l1);
			_u2 = makeUniverse(_l2);

			GetSession().unwrap()->getUniverseContext().setCurrentUniverse(clone(_u1));
		}

		void TearDown() override {
			GetSession().unwrap()->getUniverseContext().setCurrentUniverse(nullptr);
			_u2.reset();
			_u1.reset();
			_l2 = {};
			_l1 = {};
			Heliogrim::destroy();
		}
	};

	TEST_F(LevelQuery, GetLevelsAtUsesItsUniverseArgument) {
		const auto at2 = GetLevelsAt(Universe { clone(_u2) }, Vector3 { 0.F, 0.F, 0.F });
		EXPECT_TRUE(contains(at2, _l2));
		EXPECT_FALSE(contains(at2, _l1));

		const auto at1 = GetLevelsAt(Universe { clone(_u1) }, Vector3 { 0.F, 0.F, 0.F });
		EXPECT_TRUE(contains(at1, _l1));
		EXPECT_FALSE(contains(at1, _l2));
	}
}
