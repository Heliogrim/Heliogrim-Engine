#include "pch.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

import Engine.Common;
import Engine.Core;
import Engine.Level;
import std;

using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] SharedPtr<core::Universe> makeUniverse() {
			return make_sptr<core::Universe>(make_uptr<StubScene>(), DenseSet<Arci<core::Level>> { core::make_root_like_level() });
		}
	}

	TEST(UniverseSimulation, HaltingOneLeavesTheOtherRunning) {
		const auto halted = makeUniverse();
		const auto other = makeUniverse();

		halted->setSimulating(false);

		EXPECT_FALSE(halted->isSimulating());
		EXPECT_TRUE(other->isSimulating());
	}

	TEST(UniverseSimulation, ViewSkipsEmptyContextsAndHaltedUniverses) {
		auto engine = HeliogrimApi::test_engine::SpawnEngine {};
		auto empty = core::Session {};
		auto halted = core::Session {};
		auto running = core::Session {};
		auto haltedUniverse = makeUniverse();
		auto runningUniverse = makeUniverse();
		haltedUniverse->setSimulating(false);
		const std::vector<ptr<const core::Universe>> expected { runningUniverse.get() };
		halted.getUniverseContext().setCurrentUniverse(std::move(haltedUniverse));
		running.getUniverseContext().setCurrentUniverse(std::move(runningUniverse));
		const std::array<nmpt<core::UniverseContext>, 3> contexts {
			std::addressof(empty.getUniverseContext()),
			std::addressof(halted.getUniverseContext()),
			std::addressof(running.getUniverseContext())
		};

		auto seen = std::vector<ptr<const core::Universe>> {};
		for (const auto& universe : core::simulatingUniverses(contexts)) {
			seen.push_back(universe.get());
		}

		EXPECT_EQ(seen, expected);
	}
}
