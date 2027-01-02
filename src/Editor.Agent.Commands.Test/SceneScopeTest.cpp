#include "pch.h"

/**/

#include "ActorFixture.hpp"

import Editor.Agent.Commands;
import Engine.ACS;
import Engine.Common;
import Engine.Level;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace hg::test {
	class AgentSceneScope :
		public ActorFixture {};

	TEST_F(AgentSceneScope, ListsTheActorsOfItsLevels) {

		const auto first = _level->addActor(spawnActor<>());
		const auto second = _level->addActor(spawnActor<>());
		const auto scope = SceneScope { { _level.get() } };

		const auto actors = actorsOf(scope);

		ASSERT_EQ(actors.size(), 2uLL);
		EXPECT_NE(std::ranges::find(actors, first), actors.end());
		EXPECT_NE(std::ranges::find(actors, second), actors.end());
	}

	TEST_F(AgentSceneScope, ASingleActorHidesTheRestOfItsLevel) {

		const auto first = _level->addActor(spawnActor<>());
		::hg::discard = _level->addActor(spawnActor<>());
		const auto scope = SceneScope { { _level.get() }, first };

		const auto actors = actorsOf(scope);

		ASSERT_EQ(actors.size(), 1uLL);
		EXPECT_EQ(actors.front(), first);
	}
}
