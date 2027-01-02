#pragma once

#include "gtest/gtest.h"

/**/

#include <Heliogrim.Test/SpawnEngine.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Level;
#endif

namespace hg::test {
	/* Actors in a level that no universe holds; only the actor and serialization modules are live. */
	class ActorFixture :
		public ::testing::Test {
	protected:
		uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;
		Arci<engine::core::Level> _level;

		void SetUp() override {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			_level = engine::core::make_root_like_level();
		}

		void TearDown() override {
			_level = {};
			_engine.reset();
		}

		/* An actor in a volatile domain; the first component is its root. */
		template <class... Components_>
		[[nodiscard]] static VolatileActor<> spawnActor() {
			auto& registry = *engine::ActorModule::get()->getRegistry();
			auto created = CreateActor();
			((::hg::discard = created->addComponent<Components_>()), ...);
			auto* moved = registry.moveActor(created.release(), registry.acquireDomain());
			return VolatileActor<> { std::move(moved) };
		}
	};
}
