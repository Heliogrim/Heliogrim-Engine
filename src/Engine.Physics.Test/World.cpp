#include "pch.h"

/**/

#include <Jolt/Physics/Collision/Shape/BoxShape.h>

/**/

import Engine.Physics.Jolt;

using namespace hg::engine::physics;

namespace hg::test {
	namespace {
		[[nodiscard]] bool canCreateJoltShape() {
			const auto settings = JPH::BoxShapeSettings { JPH::Vec3 { 0.5F, 0.5F, 0.5F } };
			return settings.Create().IsValid();
		}
	}

	TEST(PhysicsBackend, SetupAndDestroyRoundTrip) {

		auto backend = PhysicsBackend {};

		for (auto round = 0; round < 2; ++round) {
			EXPECT_EQ(JPH::Factory::sInstance, nullptr);

			backend.setup();
			ASSERT_NE(JPH::Factory::sInstance, nullptr);
			EXPECT_NE(JPH::Factory::sInstance->Find("BoxShapeSettings"), nullptr);
			EXPECT_TRUE(canCreateJoltShape());

			backend.destroy();
			EXPECT_EQ(JPH::Factory::sInstance, nullptr);
		}
	}

	TEST(PhysicsBackend, DestroyWithoutSetupAndDoubleDestroyAreNoops) {

		auto backend = PhysicsBackend {};
		backend.destroy();

		backend.setup();
		backend.destroy();
		backend.destroy();

		EXPECT_EQ(JPH::Factory::sInstance, nullptr);
	}

	TEST(PhysicsBackend, StartStopTracksWidth) {

		SchedulerModule::structuredRuntimeTest(
			2u,
			[](nmpt<engine::Scheduler>) {
				auto backend = PhysicsBackend {};
				backend.setup();
				EXPECT_EQ(backend.width(), 0u);

				backend.start(3u);
				EXPECT_EQ(backend.width(), 3u);

				backend.stop();
				EXPECT_EQ(backend.width(), 0u);
			}
		);
	}

	TEST(PhysicsBackend, JobSystemPanicsBeforeStart) {

		auto backend = PhysicsBackend {};
		EXPECT_DEATH(std::ignore = &backend.jobSystem(), "requires a started backend");
	}

	TEST(PhysicsBackend, SecondBackendPanics) {

		auto first = PhysicsBackend {};
		first.setup();

		auto second = PhysicsBackend {};
		EXPECT_DEATH(second.setup(), "already registered by another PhysicsBackend");

		first.destroy();
	}

	TEST(PhysicsBackend, DestructorUnregisters) {

		{
			auto dropped = PhysicsBackend {};
			dropped.setup();
			ASSERT_NE(JPH::Factory::sInstance, nullptr);
		}

		EXPECT_EQ(JPH::Factory::sInstance, nullptr);

		auto next = PhysicsBackend {};
		next.setup();
		EXPECT_NE(JPH::Factory::sInstance, nullptr);
		next.destroy();
	}
}
