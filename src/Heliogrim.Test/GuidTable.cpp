#include "pch.h"

/**/

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;

using namespace HeliogrimApi;
using namespace hg;

// gtest TEST bodies declare a member function TestBody(), which hides the fixture archetype of that name.
using Body = HeliogrimApi::TestBody;

namespace HeliogrimApi {
	namespace {
		class GuidTable :
			public ::testing::Test {
		protected:
			uptr<test_engine::SpawnEngine> _engine;
			engine::acs::DomainId _domain {};

		protected:
			void SetUp() override {
				_engine = make_uptr<test_engine::SpawnEngine>();
				_domain = registry().acquireDomain();
			}

			void TearDown() override {
				registry().debugDestroyLive(_domain);
				_engine.reset();
			}

		protected:
			[[nodiscard]] ref<engine::acs::Registry> registry() const noexcept {
				return *engine::ActorModule::get()->getRegistry();
			}
		};

		using GuidTableDeathTest = GuidTable;
	}

	TEST_F(GuidTable, HomedActorsAreFound) {
		auto* const pooled = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
		auto* const sealed = registry().createActors(&Body::actorClass(), 1uLL, _domain).front();
		EXPECT_TRUE(registry().contains(pooled->guid()));
		EXPECT_TRUE(registry().contains(sealed->guid()));
		// pool key equals map key: the pool still finds the guid the table holds
		EXPECT_NE(registry().getOrCreateActorPool<Actor>()->get(pooled->guid()), nullptr);
	}

	TEST_F(GuidTable, VolatileActorIsNotFound) {
		auto actor = CreateActor();
		EXPECT_FALSE(registry().contains(actor->guid()));
	}

	TEST_F(GuidTable, HomingAndMoveKeepEntry) {
		auto volatileActor = CreateActor(&Body::actorClass());
		const auto guid = volatileActor->guid();
		EXPECT_FALSE(registry().contains(guid));
		auto* const homed = registry().moveActor(volatileActor.get(), _domain);
		(void)volatileActor.release();
		EXPECT_TRUE(registry().contains(guid));
		auto* const moved = registry().moveActor(homed, registry().acquireDomain());
		EXPECT_TRUE(registry().contains(guid));
		registry().destroyArchetypeActor(moved);
		EXPECT_FALSE(registry().contains(guid));
	}

	TEST_F(GuidTable, InvalidGuidMakesNoEntry) {
		auto volatileActor = CreateActor(&Body::actorClass());
		volatileActor->unsafe_set_guid(invalid_actor_guid);
		auto* const homed = registry().moveActor(volatileActor.get(), _domain);
		(void)volatileActor.release();
		EXPECT_FALSE(registry().contains(invalid_actor_guid));
		registry().destroyArchetypeActor(homed);
	}

	TEST_F(GuidTable, InvalidGuidSurvivesLevelToLevelMove) {
		auto volatileActor = CreateActor(&Body::actorClass());
		volatileActor->unsafe_set_guid(invalid_actor_guid);
		auto* const homed = registry().moveActor(volatileActor.get(), _domain);
		(void)volatileActor.release();
		auto* const moved = registry().moveActor(homed, registry().acquireDomain());
		ASSERT_NE(moved, nullptr);
		EXPECT_FALSE(registry().contains(invalid_actor_guid));
		registry().destroyArchetypeActor(moved);
	}

	TEST_F(GuidTable, DestroyErases) {
		ptr<Actor> pooled = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
		const auto guid = pooled->guid();
		registry().destroyActor(::hg::move(pooled));
		EXPECT_FALSE(registry().contains(guid));
	}

	TEST_F(GuidTable, DestroyMovedPooledErases) {
		ptr<Actor> pooled = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
		const auto guid = pooled->guid();
		ptr<Actor> moved = registry().moveActor(pooled, registry().acquireDomain());
		EXPECT_TRUE(registry().contains(guid));
		registry().destroyActor(::hg::move(moved));
		EXPECT_FALSE(registry().contains(guid));
	}

	TEST_F(GuidTableDeathTest, DuplicateGuidAsserts) {
		auto firstVolatile = CreateActor(&Body::actorClass());
		auto second = CreateActor(&Body::actorClass());
		const auto guid = firstVolatile->guid();
		second->unsafe_set_guid(guid);

		std::ignore = registry().moveActor(firstVolatile.get(), _domain);
		(void)firstVolatile.release();
		ASSERT_TRUE(registry().contains(guid));

		// Debug builds die in the child; the parent still owns `second` as a volatile actor.
		ptr<Actor> homed = nullptr;
		EXPECT_DEBUG_DEATH(
			{
				homed = registry().moveActor(second.get(), _domain);
				(void)second.release();
			},
			""
		);
	#if defined(NDEBUG)
		// The duplicate was homed without an entry; destroying it must leave the first's entry intact.
		registry().destroyArchetypeActor(homed);
	#endif
		EXPECT_TRUE(registry().contains(guid));
	}

	TEST_F(GuidTableDeathTest, CreateActorWithLiveGuidKeepsFirst) {
		auto* const first = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
		const auto guid = first->guid();
		const auto handle = registry().handleOf(*first);
		ptr<Actor> second = nullptr;
		EXPECT_DEBUG_DEATH({ second = registry().createActor<Actor>(_domain, guid, ActorInitializer { registry() }); }, "");
	#if defined(NDEBUG)
		EXPECT_EQ(second, nullptr);
	#endif
		EXPECT_EQ(registry().handleOf(*first), handle);
		EXPECT_EQ(registry().resolve(handle), first);
		EXPECT_TRUE(registry().contains(guid));
	}
}
