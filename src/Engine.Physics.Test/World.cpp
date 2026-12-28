#include "pch.h"

/**/

#include <Jolt/Jolt.h>
#include <Jolt/Core/Core.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

/**/

import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] bool canCreateJoltShape() {
			const auto settings = JPH::BoxShapeSettings { JPH::Vec3 { 0.5F, 0.5F, 0.5F } };
			return settings.Create().IsValid();
		}

		/** Drops a dynamic unit box from 5 m onto a static floor, 120 steps at 1/60, and returns its end position relative to `origin_`. */
		[[nodiscard]] math::dvec3 dropBox(ref<const math::WorldPosition> origin_) {

			auto end = math::dvec3 {};
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto boxShape = backend.shapes().acquire(ShapeDesc {});
					const auto floorShape = backend.shapes().acquire(
						ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 50.F, 0.5F, 50.F }, .radius = 0.F }
					);

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .origin = origin_ });

						std::ignore = world->createBody(
							BodyDesc {
								.shape = floorShape,
								.motion = MotionType::eStatic,
								.layer = ObjectLayer::eStatic,
								.position = origin_ + math::dvec3 { 0.0, -0.5, 0.0 }
							}
						);
						const auto box = world->createBody(
							BodyDesc {
								.shape = boxShape,
								.motion = MotionType::eDynamic,
								.layer = ObjectLayer::eMoving,
								.tier = BodyTier::eFull,
								.position = origin_ + math::dvec3 { 0.0, 5.0, 0.0 }
							}
						);

						for (auto step = 0; step < 120; ++step) {
							world->step(1.F / 60.F, 1u);
						}

						end = world->transform(box).first - origin_;
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(floorShape);
					backend.destroy();
				}
			);
			return end;
		}

		void steppedSphereScene(
			const FnRef<void(ref<PhysicsWorld>, BodyHandle, ref<const BodyDesc>)> fn_,
			ref<const PhysicsWorldLimits> limits_ = PhysicsWorldLimits {}
		) {
			SchedulerModule::structuredRuntimeTest(
				4u,
				[&](nmpt<engine::Scheduler>) {
					auto backend = PhysicsBackend {};
					backend.setup();
					backend.start(4u);

					const auto sphereShape = backend.shapes().acquire(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });
					const auto boxShape = backend.shapes().acquire(ShapeDesc {});

					{
						auto world = backend.makeWorld(PhysicsWorldDesc { .limits = limits_ });

						std::ignore = world->createBody(
							BodyDesc { .shape = boxShape, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic }
						);
						const auto sphereDesc = BodyDesc {
							.shape = sphereShape,
							.motion = MotionType::eDynamic,
							.layer = ObjectLayer::eMoving,
							.tier = BodyTier::eFull,
							.position = math::WorldPosition {} + math::dvec3 { 0.0, 5.0, 0.0 },
							.allowTierSwitch = true
						};
						const auto sphere = world->createBody(sphereDesc);

						world->step(1.F / 60.F, 1u);
						fn_(*world, sphere, sphereDesc);
					}

					backend.shapes().release(boxShape);
					backend.shapes().release(sphereShape);
					backend.destroy();
				}
			);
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

	TEST(ShapeFactoryTest, EqualDescSharesHandle) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto first = backend.shapes().acquire(ShapeDesc {});
		const auto second = backend.shapes().acquire(ShapeDesc {});
		EXPECT_EQ(first, second);
		EXPECT_EQ(backend.shapes().liveShapes(), 1u);

		backend.shapes().release(first);
		EXPECT_EQ(backend.shapes().liveShapes(), 1u);

		backend.shapes().release(second);
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		backend.destroy();
	}

	TEST(ShapeFactoryTest, DifferentDescsGetDifferentHandles) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto box = backend.shapes().acquire(ShapeDesc {});
		const auto sphere = backend.shapes().acquire(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 1.F });
		EXPECT_NE(box, sphere);
		EXPECT_EQ(backend.shapes().liveShapes(), 2u);

		backend.shapes().release(box);
		backend.shapes().release(sphere);
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		backend.destroy();
	}

	TEST(PhysicsWorldTest, BodyFallsOntoFloor) {

		const auto end = dropBox(math::WorldPosition {});

		EXPECT_GE(end.y, 0.4);
		EXPECT_LE(end.y, 0.6);
	}

	TEST(PhysicsWorldTest, OriginOffsetIsInvisible) {

		const auto near = dropBox(math::WorldPosition {});
		const auto far = dropBox(math::WorldPosition { math::dvec3 { 3000.0, 0.0, 0.0 } });

		EXPECT_NEAR(far.x, near.x, 1e-4);
		EXPECT_NEAR(far.y, near.y, 1e-4);
		EXPECT_NEAR(far.z, near.z, 1e-4);
	}

	TEST(PhysicsWorldTest, HandleIsStableAndDies) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto shape = backend.shapes().acquire(ShapeDesc {});
		auto world = backend.makeWorld(PhysicsWorldDesc {});

		EXPECT_FALSE(world->alive(invalidBody));

		const auto first = world->createBody(BodyDesc { .shape = shape, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic });
		EXPECT_TRUE(world->alive(first));

		world->destroyBody(first);
		EXPECT_FALSE(world->alive(first));

		// The recycled index must not revive the old handle.
		const auto second = world->createBody(BodyDesc { .shape = shape, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic });
		EXPECT_TRUE(world->alive(second));
		constexpr auto indexMask = 0x7FFFFFu;
		EXPECT_EQ(second.bits & indexMask, first.bits & indexMask);
		EXPECT_NE(second, first);
		EXPECT_FALSE(world->alive(first));
		EXPECT_FALSE(world->alive(BodyHandle { 0x80000001u }));
		EXPECT_FALSE(world->alive(BodyHandle { indexMask }));

		world.reset();
		backend.shapes().release(shape);
		backend.destroy();
	}

	TEST(PhysicsWorldTest, MovedBodiesListsActiveOnly) {
		steppedSphereScene(
			[](ref<PhysicsWorld> world_, const BodyHandle sphere_, ref<const BodyDesc>) {
				EXPECT_FALSE(world_.hasMoved(sphere_));
				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				ASSERT_EQ(world_.movedBodies().size(), 1uz);
				EXPECT_EQ(world_.movedBodies().front(), sphere_);
				EXPECT_TRUE(world_.hasMoved(sphere_));
			}
		);
	}

	TEST(PhysicsWorldTest, MovedBodiesSkipsDestroyedBody) {
		steppedSphereScene(
			[](ref<PhysicsWorld> world_, const BodyHandle sphere_, ref<const BodyDesc>) {
				world_.destroyBody(sphere_);
				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				EXPECT_TRUE(world_.movedBodies().empty());
			}
		);
	}

	TEST(PhysicsWorldTest, MovedBodiesFollowsAReusedIndex) {
		steppedSphereScene(
			[](ref<PhysicsWorld> world_, const BodyHandle sphere_, ref<const BodyDesc> desc_) {
				const auto index = [](const BodyHandle body_) { return JPH::BodyID { body_.bits }.GetIndex(); };
				world_.destroyBody(sphere_);
				const auto second = world_.createBody(desc_);
				ASSERT_EQ(index(second), index(sphere_));

				// both bodies were deactivated on the same index, only the living one is listed
				world_.requestTier(second, BodyTier::eFrozen);
				world_.step(1.F / 60.F, 1u);
				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				ASSERT_EQ(world_.movedBodies().size(), 1uz);
				EXPECT_EQ(world_.movedBodies().front(), second);
				EXPECT_TRUE(world_.hasMoved(second));

				world_.destroyBody(second);
				EXPECT_FALSE(world_.hasMoved(second));

				const auto third = world_.createBody(desc_);
				ASSERT_EQ(index(third), index(second));
				EXPECT_FALSE(world_.hasMoved(third));
			}
		);
	}

	TEST(PhysicsWorldTest, MovedBodiesSkipsAStaticBodyOnAReusedIndex) {
		steppedSphereScene(
			[](ref<PhysicsWorld> world_, const BodyHandle sphere_, ref<const BodyDesc> desc_) {
				world_.destroyBody(sphere_);
				const auto resting = world_.createBody(
					BodyDesc { .shape = desc_.shape, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic }
				);
				ASSERT_EQ(JPH::BodyID { resting.bits }.GetIndex(), JPH::BodyID { sphere_.bits }.GetIndex());

				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				EXPECT_TRUE(world_.movedBodies().empty());
				EXPECT_FALSE(world_.hasMoved(resting));
			}
		);
	}

	TEST(PhysicsWorldTest, SwappingBodiesBetweenDrainsHasNoLimit) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto shape = backend.shapes().acquire(ShapeDesc {});
		auto world = backend.makeWorld(PhysicsWorldDesc { .limits = PhysicsWorldLimits { .maxBodies = 4u } });

		const auto desc = BodyDesc {
			.shape = shape,
			.motion = MotionType::eDynamic,
			.layer = ObjectLayer::eMoving,
			.tier = BodyTier::eFull
		};

		auto body = world->createBody(desc);
		for (auto i = 0u; i < 20u; ++i) {
			world->destroyBody(body);
			body = world->createBody(desc);
		}

		auto events = PhysicsEvents {};
		world->drainEvents(events);

		ASSERT_EQ(world->movedBodies().size(), 1uz);
		EXPECT_EQ(world->movedBodies().front(), body);

		world.reset();
		backend.shapes().release(shape);
		backend.destroy();
	}

	TEST(PhysicsWorldTest, FreezingBetweenDrainsHasNoLimit) {
		steppedSphereScene(
			[](ref<PhysicsWorld> world_, const BodyHandle sphere_, ref<const BodyDesc>) {
				for (auto i = 0u; i < 20u; ++i) {
					world_.requestTier(sphere_, BodyTier::eFull);
					world_.step(1.F / 60.F, 1u);
					world_.requestTier(sphere_, BodyTier::eFrozen);
					world_.step(1.F / 60.F, 1u);
				}

				auto events = PhysicsEvents {};
				world_.drainEvents(events);

				ASSERT_EQ(world_.movedBodies().size(), 1uz);
				EXPECT_EQ(world_.movedBodies().front(), sphere_);

				world_.drainEvents(events);

				EXPECT_TRUE(world_.movedBodies().empty());
			},
			PhysicsWorldLimits { .maxBodies = 4u }
		);
	}

	TEST(PhysicsWorldTest, StepAfterBackendStopPanics) {

		SchedulerModule::structuredRuntimeTest(
			2u,
			[](nmpt<engine::Scheduler>) {
				auto backend = PhysicsBackend {};
				backend.setup();
				backend.start(2u);

				auto world = backend.makeWorld(PhysicsWorldDesc {});
				backend.stop();

				EXPECT_DEATH(world->step(1.F / 60.F, 1u), "requires a started backend");

				world.reset();
				backend.destroy();
			}
		);
	}

	TEST(PhysicsWorldTest, CreateBodyBeyondMaxBodiesPanics) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto shape = backend.shapes().acquire(ShapeDesc {});
		auto world = backend.makeWorld(PhysicsWorldDesc { .limits = PhysicsWorldLimits { .maxBodies = 2u } });

		const auto desc = BodyDesc { .shape = shape, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic };
		std::ignore = world->createBody(desc);
		std::ignore = world->createBody(desc);
		EXPECT_DEATH(std::ignore = world->createBody(desc), "maxBodies");

		world.reset();
		backend.shapes().release(shape);
		backend.destroy();
	}

	TEST(PhysicsWorldTest, CreateBodyWithUnknownLayerPanics) {

		auto backend = PhysicsBackend {};
		backend.setup();

		const auto shape = backend.shapes().acquire(ShapeDesc {});
		auto world = backend.makeWorld(PhysicsWorldDesc {});

		const auto desc = BodyDesc { .shape = shape, .layer = static_cast<ObjectLayer>(7u) };
		EXPECT_DEATH(std::ignore = world->createBody(desc), "outside ObjectLayer");

		world.reset();
		backend.shapes().release(shape);
		backend.destroy();
	}

	TEST(PhysicsWorldTest, ZeroLimitPanics) {

		auto backend = PhysicsBackend {};
		backend.setup();

		EXPECT_DEATH(
			std::ignore = backend.makeWorld(PhysicsWorldDesc { .limits = PhysicsWorldLimits { .maxBodyPairs = 0u } }),
			"maxBodyPairs"
		);

		backend.destroy();
	}

	TEST(PhysicsBackend, JoltConfigMatches) {
		EXPECT_TRUE(JPH::VerifyJoltVersionID());
	}

	TEST(PhysicsBackend, PrecisionFollowsOption) {
		EXPECT_EQ(PhysicsBackend::doublePrecision(), HG_TEST_EXPECT_DOUBLE_PRECISION == 1);
	}
}
