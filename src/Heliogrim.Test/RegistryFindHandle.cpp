#include "pch.h"

/**/

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;
import Heliogrim.Actors;

using namespace hg;

namespace hg::test {
	namespace {
		using HeliogrimApi::test_engine::SpawnEngine;
	}

	TEST(RegistryFindHandle, FindsHomedPooledActor) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		ASSERT_EQ(registry.moveActor(actor.get(), registry.acquireDomain()), actor.get());

		EXPECT_EQ(registry.findHandle(actor->guid()).value(), registry.handleOf(*actor));
	}

	TEST(RegistryFindHandle, FindsHomedArchetypeActor) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor<CameraActor>();
		auto* const homed = registry.moveActor(actor.get(), registry.acquireDomain());
		ASSERT_NE(homed, actor.get());
		(void)actor.release();

		EXPECT_EQ(registry.findHandle(homed->guid()).value(), registry.handleOf(*homed));

		registry.destroyArchetypeActor(homed);
	}

	TEST(RegistryFindHandle, SkipsVolatileDomain) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		auto camera = CreateActor<CameraActor>();

		EXPECT_EQ(registry.findHandle(actor->guid()), None);
		EXPECT_EQ(registry.findHandle(camera->guid()), None);
	}

	TEST(RegistryFindHandle, FollowsDomainMoveAndDestroy) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		const auto guid = actor->guid();
		ASSERT_EQ(registry.moveActor(actor.get(), registry.acquireDomain()), actor.get());
		const auto before = registry.handleOf(*actor);

		ASSERT_EQ(registry.moveActor(actor.get(), registry.acquireDomain()), actor.get());
		const auto after = registry.handleOf(*actor);
		ASSERT_NE(after, before);
		EXPECT_EQ(registry.findHandle(guid).value(), registry.handleOf(*actor));

		auto* raw = static_cast<ptr<Actor>>(actor.release());
		registry.destroyActor(::hg::move(raw));
		EXPECT_EQ(registry.findHandle(guid), None);
	}

	TEST(RegistryFindHandle, UnknownGuidIsNone) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();

		EXPECT_EQ(registry.findHandle(ActorGuid { generate_actor_guid() }), None);
	}
}
