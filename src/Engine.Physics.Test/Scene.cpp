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
import std;

using namespace hg::engine::physics;
using namespace hg;

/**/

namespace hg::test {
	class PhysicsSceneTest :
		public ::testing::Test {
	protected:
		void TearDown() override {
			// every exit path of a test must release bodies, shapes and the world before the harness destroys the backend
			_system.cleanup();
		}

	protected:
		SceneHarness _harness;
		PhysicsSceneSystem _system;
		BoxShapeCollisionComponent _box = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		SphereShapeCollisionComponent _sphere = SphereShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };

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

		// removing the model destroys its body while the world is still alive
		const auto body = hit->body;
		auto removed = std::array<ptr<const SceneComponent>, 1> { &_box };
		_system.remove(_box.getMetaClass(), removed);
		EXPECT_FALSE(_system.world()->alive(body));
		EXPECT_EQ(backend.shapes().liveShapes(), 0u);

		addBox();
		EXPECT_EQ(backend.shapes().liveShapes(), 1u);

		_system.cleanup();

		EXPECT_EQ(backend.shapes().liveShapes(), 0u);
		EXPECT_FALSE(_system.world().has_value());

		// the harness destroys the backend afterwards, which asserts on any live world or shape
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
}
