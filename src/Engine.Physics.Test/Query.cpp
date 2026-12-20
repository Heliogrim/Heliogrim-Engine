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

namespace hg::test {
	class Query :
		public ::testing::Test {
	protected:
		SceneHarness _harness;
		PhysicsSceneSystem _system;
		ref<PhysicsBackend> _backend = _harness.physics().backend();
		UniquePtr<PhysicsWorld> _world;
		Vector<ShapeHandle> _shapes;

	protected:
		void TearDown() override {
			_system.cleanup();
			_world.reset();
			for (const auto shape : _shapes) {
				_backend.shapes().release(shape);
			}
		}

	protected:
		void open(ref<const math::WorldPosition> origin_) {
			_world = _backend.makeWorld(PhysicsWorldDesc { .origin = origin_ });
		}

		[[nodiscard]] ShapeHandle shape(ref<const ShapeDesc> desc_) {
			_shapes.push_back(_backend.shapes().acquire(desc_));
			return _shapes.back();
		}

		[[nodiscard]] BodyHandle staticBody(const ShapeHandle shape_, ref<const math::WorldPosition> position_) {
			return _world->createBody(
				BodyDesc { .shape = shape_, .motion = MotionType::eStatic, .layer = ObjectLayer::eStatic, .position = position_ }
			);
		}
	};

	TEST_F(Query, RayHitsBoxAtFarOrigin) {

		const auto origin = math::WorldPosition { math::dvec3 { 3000.0, 0.0, 0.0 } };
		open(origin);
		const auto box = staticBody(shape(ShapeDesc {}), origin);

		const auto hit = _world->rayCast(math::WorldPosition { math::dvec3 { 2990.0, 0.0, 0.0 } }, math::fvec3 { 20.F, 0.F, 0.F });

		ASSERT_TRUE(hit.has_value());
		EXPECT_EQ(hit->body, box);
		EXPECT_GE(hit->point.asDouble().x, 2999.49);
		EXPECT_LE(hit->point.asDouble().x, 2999.51);
		EXPECT_NEAR(hit->normal.x, -1.F, 1e-4F);
		EXPECT_NEAR(hit->normal.y, 0.F, 1e-4F);
		EXPECT_NEAR(hit->normal.z, 0.F, 1e-4F);
		EXPECT_NEAR(hit->fraction, 0.475F, 1e-3F);
	}

	TEST_F(Query, RayMissReturnsNone) {

		open(math::WorldPosition {});
		std::ignore = staticBody(shape(ShapeDesc {}), math::WorldPosition {});

		const auto hit = _world->rayCast(math::WorldPosition { math::dvec3 { -10.0, 5.0, 0.0 } }, math::fvec3 { 20.F, 0.F, 0.F });

		EXPECT_FALSE(hit.has_value());
	}

	TEST_F(Query, RayReturnsClosestOfTwo) {

		open(math::WorldPosition {});
		const auto boxShape = shape(ShapeDesc {});
		std::ignore = staticBody(boxShape, math::WorldPosition { math::dvec3 { 10.0, 0.0, 0.0 } });
		const auto near = staticBody(boxShape, math::WorldPosition { math::dvec3 { 5.0, 0.0, 0.0 } });

		const auto hit = _world->rayCast(math::WorldPosition {}, math::fvec3 { 20.F, 0.F, 0.F });

		ASSERT_TRUE(hit.has_value());
		EXPECT_EQ(hit->body, near);
		EXPECT_NEAR(hit->fraction, 4.5F / 20.F, 1e-3F);
	}

	TEST_F(Query, ShapeCastStopsAtWall) {

		const auto origin = math::WorldPosition { math::dvec3 { 3000.0, 0.0, 0.0 } };
		open(origin);
		const auto wall = staticBody(
			shape(ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 0.5F, 5.F, 5.F }, .radius = 0.F }),
			origin
		);
		const auto ball = shape(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });

		const auto hit = _world->shapeCast(
			ball,
			math::WorldPosition { math::dvec3 { 2990.0, 0.0, 0.0 } },
			math::fquaternion::make_identity(),
			math::fvec3 { 20.F, 0.F, 0.F }
		);

		// sphere centre stops at x = 2999, wall face is at x = 2999.5.
		ASSERT_TRUE(hit.has_value());
		EXPECT_EQ(hit->body, wall);
		EXPECT_NEAR(hit->fraction, 9.F / 20.F, 1e-3F);
		EXPECT_NEAR(hit->point.asDouble().x, 2999.5, 1e-2);
		EXPECT_NEAR(hit->point.asDouble().y, 0.0, 1e-2);
		EXPECT_NEAR(hit->point.asDouble().z, 0.0, 1e-2);
		EXPECT_NEAR(hit->normal.x, -1.F, 1e-3F);
		EXPECT_NEAR(hit->normal.y, 0.F, 1e-3F);
		EXPECT_NEAR(hit->normal.z, 0.F, 1e-3F);
	}

	TEST_F(Query, ZeroDeltaShapeCastAsserts) {

		GTEST_FLAG_SET(death_test_style, "threadsafe");

		open(math::WorldPosition {});
		const auto ball = shape(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });

		EXPECT_DEATH(
			std::ignore = _world->shapeCast(
				ball,
				math::WorldPosition {},
				math::fquaternion::make_identity(),
				math::fvec3 { 0.F, 0.F, 0.F }
			),
			"non-zero delta"
		);
	}

	TEST_F(Query, OverlapFindsBothBodies) {

		open(math::WorldPosition {});
		const auto boxShape = shape(ShapeDesc {});
		const auto ball = shape(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.5F });
		const auto left = staticBody(boxShape, math::WorldPosition { math::dvec3 { -0.4, 0.0, 0.0 } });
		const auto right = staticBody(boxShape, math::WorldPosition { math::dvec3 { 0.4, 0.0, 0.0 } });
		std::ignore = staticBody(boxShape, math::WorldPosition { math::dvec3 { 50.0, 0.0, 0.0 } });

		// A stale entry proves that overlap clears the output first.
		auto found = Vector<BodyHandle> { invalidBody };
		_world->overlap(ball, math::WorldPosition {}, math::fquaternion::make_identity(), found);

		auto expected = Vector<BodyHandle> { left, right };
		std::ranges::sort(expected);
		std::ranges::sort(found);
		EXPECT_EQ(found, expected);
	}

	TEST_F(Query, ServiceForwardsToSceneWorld) {

		const auto service = PhysicsQueryService { _system };
		const auto from = math::WorldPosition { math::dvec3 { 0.0, 0.0, -10.0 } };
		const auto delta = math::fvec3 { 0.F, 0.F, 20.F };
		const auto rotation = math::fquaternion::make_identity();
		const auto probe = shape(ShapeDesc { .kind = ShapeKind::eSphere, .radius = 0.25F });
		auto found = Vector<BodyHandle> {};

		// no world: nothing to hit, nothing to overlap, a stale output is cleared
		found.push_back(invalidBody);
		EXPECT_FALSE(service.rayCast(from, delta).has_value());
		EXPECT_FALSE(service.shapeCast(probe, from, rotation, delta).has_value());
		service.overlap(probe, math::WorldPosition {}, rotation, found);
		EXPECT_TRUE(found.empty());

		_system.prepare();

		auto component = BoxShapeCollisionComponent { ComponentGuid {}, CachedActorPointer {}, nullptr };
		component.extent = math::Vector3f32 { 2.F, 2.F, 2.F };
		auto batch = std::array<ptr<SceneComponent>, 1> { &component };
		_system.add(component.getMetaClass(), batch);

		const auto hit = service.rayCast(from, delta);
		ASSERT_TRUE(hit.has_value());
		EXPECT_TRUE(_system.world()->alive(hit->body));
		EXPECT_NEAR(hit->point.asDouble().z, -1.0, 1e-3);

		const auto cast = service.shapeCast(probe, from, rotation, delta);
		ASSERT_TRUE(cast.has_value());
		EXPECT_EQ(cast->body, hit->body);

		service.overlap(probe, math::WorldPosition {}, rotation, found);
		ASSERT_EQ(found.size(), 1u);
		EXPECT_EQ(found.front(), hit->body);

		_system.cleanup();

		found.push_back(hit->body);
		EXPECT_FALSE(service.rayCast(from, delta).has_value());
		EXPECT_FALSE(service.shapeCast(probe, from, rotation, delta).has_value());
		service.overlap(probe, math::WorldPosition {}, rotation, found);
		EXPECT_TRUE(found.empty());
	}
}
