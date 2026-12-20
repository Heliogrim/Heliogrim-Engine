#include "pch.h"

/**/

import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace hg::test {
	class Query :
		public ::testing::Test {
	protected:
		void SetUp() override {
			_backend.setup();
		}

		void TearDown() override {
			_world.reset();
			for (const auto shape : _shapes) {
				_backend.shapes().release(shape);
			}
			_backend.destroy();
		}

	protected:
		PhysicsBackend _backend = PhysicsBackend {};
		UniquePtr<PhysicsWorld> _world;
		Vector<ShapeHandle> _shapes;

	protected:
		void open(ref<const math::WorldPosition> origin_) {
			_world = _backend.makeWorld(PhysicsWorldDesc { .origin = origin_ });
		}

		[[nodiscard]] ShapeHandle shape(ref<const ShapeDesc> desc_) {
			_shapes.push_back(_backend.shapes().acquire(desc_));
			return _shapes.back();
		}

		[[nodiscard]] BodyHandle staticBody(ShapeHandle shape_, ref<const math::WorldPosition> position_) {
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
			""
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
}
