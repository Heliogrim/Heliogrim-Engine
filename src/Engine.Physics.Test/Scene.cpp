#include "pch.h"

/**/

#include "SceneHarness.hpp"

/**/

import Engine.ACS;
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Components;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Reflect;
import Engine.Scene;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg;

/**/

namespace hg::test {
	class PhysicsSceneTest :
		public ::testing::Test {
	protected:
		SceneHarness _harness;
		PhysicsSceneSystem _system;
		BoxShapeCollisionComponent _box = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		SphereShapeCollisionComponent _sphere = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };

	protected:
		void TearDown() override {
			// every exit path of a test must release bodies, shapes and the world before the harness destroys the backend
			_system.cleanup();
		}

	protected:
		void addBox() {
			_box.extent = math::Vector3f32 { 2.F, 2.F, 2.F };
			auto batch = std::array<ptr<SceneComponent>, 1> { &_box };
			_system.add(_box.getMetaClass(), batch);
		}
	};

	TEST_F(PhysicsSceneTest, PrepareCreatesWorldAndCleanupReleasesEverything) {

		auto& backend = _harness.physics().backend();

		EXPECT_FALSE(_system.world().has_value());

		_system.prepare();
		ASSERT_TRUE(_system.world().has_value());

		addBox();

		EXPECT_EQ(backend.shapes().liveShapes(), 1u);
		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());

		const auto body = hit->body;
		auto removed = std::array<ptr<const SceneComponent>, 1> { &_box };
		_system.remove(_box.getMetaClass(), removed);
		EXPECT_FALSE(_system.world()->alive(body));
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		addBox();
		EXPECT_EQ(backend.shapes().liveShapes(), 1u);

		_system.readback();
		EXPECT_EQ(_system.events().epoch, 1u);

		_system.cleanup();

		EXPECT_EQ(backend.shapes().liveShapes(), 0u);
		EXPECT_FALSE(_system.world().has_value());
		EXPECT_EQ(_system.events().epoch, 0u);

		// the harness destroys the backend afterwards, which asserts on any live world or shape
	}

	TEST_F(PhysicsSceneTest, PrepareAfterCleanupAddsOneBodyPerComponent) {

		_system.prepare();
		_system.cleanup();
		_system.prepare();
		addBox();

		auto& shapes = _harness.physics().backend().shapes();
		const auto probe = shapes.acquire(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });
		auto bodies = Vector<BodyHandle> {};
		_system.world()->overlap(probe, math::WorldPosition {}, math::fquaternion { 0.F, 0.F, 0.F, 1.F }, bodies);
		shapes.release(probe);

		EXPECT_EQ(bodies.size(), 1u);
	}

	TEST_F(PhysicsSceneTest, UpdateMovesTheBody) {

		_system.prepare();
		addBox();

		_box.setRelativeLocationAndRotator(math::Location { 5.F, 6.F, 7.F }, math::Rotator {});
		_system.update(engine::scene::SceneUpdateFlags {});

		auto& world = _system.world().value();
		const auto from = math::WorldPosition { math::dvec3 { 5.0, 6.0, -10.0 } };
		const auto hit = world.rayCast(from, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());

		const auto [position, rotation] = world.transform(hit->body);
		EXPECT_NEAR(position.asDouble().x, 5.0, 1e-4);
		EXPECT_NEAR(position.asDouble().y, 6.0, 1e-4);
		EXPECT_NEAR(position.asDouble().z, 7.0, 1e-4);

		const auto stale = world.rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		EXPECT_FALSE(stale.has_value());
	}

	TEST_F(PhysicsSceneTest, SphereModelFallsAndReadsBack) {

		_system.prepare();

		_sphere.radius = math::Vector1f32 { 0.5F };
		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 10.F, 0.F }, math::Rotator {});
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		auto& world = _system.world().value();
		const auto hit = world.rayCast(math::WorldPosition { math::dvec3 { 0.0, 10.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		const auto before = world.transform(hit->body).first.asDouble().y;

		for (auto i = 0u; i < 30u; ++i) {
			world.step(1.F / 60.F, 1u);
		}

		const auto after = world.transform(hit->body).first.asDouble().y;
		EXPECT_LT(after, before);

		_system.readback();
		EXPECT_LT(_sphere.getUniverseLocation().into().y, 10.F);
		EXPECT_NEAR(_sphere.getUniverseLocation().into().y, static_cast<float>(after), 1e-3);
	}

	TEST_F(PhysicsSceneTest, BackendWidthIsClampedToWorkers) {

		const auto width = _harness.physics().backend().width();
		EXPECT_GE(width, 1u);
		EXPECT_LE(width, static_cast<u32>(engine::Scheduler::get().value().getWorkerCount()));
	}

	TEST_F(PhysicsSceneTest, FrameLoopFallsUnderGravity) {

		_system.prepare();

		_sphere.radius = math::Vector1f32 { 0.5F };
		_sphere.setRelativeLocationAndRotator(math::Location { 0.F, 10.F, 0.F }, math::Rotator {});
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		constexpr auto frames = 60u;
		constexpr auto dt = 1.F / 60.F;

		auto previous = _sphere.getUniverseLocation().into().y;
		for (auto i = 0u; i < frames; ++i) {
			_system.update(engine::scene::SceneUpdateFlags {});
			_system.world()->step(dt, 1u);
			_system.readback();

			const auto height = _sphere.getUniverseLocation().into().y;
			EXPECT_LT(height, previous) << "frame " << i;
			previous = height;
		}

		// free fall over one second, 20 % tolerance
		const auto fallen = 10.F - previous;
		EXPECT_NEAR(fallen, 0.5F * 9.81F * frames * dt * frames * dt, 0.2F * 4.905F);
	}

	TEST_F(PhysicsSceneTest, BoxWithoutWorldCreatesNoBody) {

		auto& backend = _harness.physics().backend();

		addBox();
		_box.setRelativeLocationAndRotator(math::Location { 1.F, 2.F, 3.F }, math::Rotator {});
		_system.update(engine::scene::SceneUpdateFlags {});
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		auto removed = std::array<ptr<const SceneComponent>, 1> { &_box };
		_system.remove(_box.getMetaClass(), removed);
		EXPECT_FALSE(_system.world().has_value());
	}

	TEST_F(PhysicsSceneTest, ZeroExtentBoxIsClamped) {

		_system.prepare();
		_box.extent = math::Vector3f32 { 0.F, 0.F, 0.F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_box };
		_system.add(_box.getMetaClass(), batch);

		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		EXPECT_TRUE(_system.world()->alive(hit->body));
	}

	TEST_F(PhysicsSceneTest, SphereWithoutWorldCreatesNoBody) {

		auto& backend = _harness.physics().backend();

		_sphere.radius = math::Vector1f32 { 0.5F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);
		_system.update(engine::scene::SceneUpdateFlags {});
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		auto removed = std::array<ptr<const SceneComponent>, 1> { &_sphere };
		_system.remove(_sphere.getMetaClass(), removed);
		EXPECT_FALSE(_system.world().has_value());
	}

	TEST_F(PhysicsSceneTest, ZeroRadiusSphereIsClamped) {

		_system.prepare();
		_sphere.radius = math::Vector1f32 { 0.F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &_sphere };
		_system.add(_sphere.getMetaClass(), batch);

		const auto hit = _system.world()->rayCast(math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } }, math::fvec3 { 0.F, 0.F, 20.F });
		ASSERT_TRUE(hit.has_value());
		EXPECT_TRUE(_system.world()->alive(hit->body));
	}
}
