#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		void expectDirection(ref<const math::dvec2> angles_, ref<const math::dvec3> expected_, const f64 tolerance_) {
			const auto direction = directionOf(angles_);
			EXPECT_NEAR(direction.x, expected_.x, tolerance_) << angles_.x << ", " << angles_.y;
			EXPECT_NEAR(direction.y, expected_.y, tolerance_) << angles_.x << ", " << angles_.y;
			EXPECT_NEAR(direction.z, expected_.z, tolerance_) << angles_.x << ", " << angles_.y;
		}
	}

	TEST(DirectionMapping, KnownDirections) {
		struct Known {
			math::dvec2 angles;
			math::dvec3 direction;
		};

		constexpr auto known = std::array {
			Known { { 0.0, 0.0 }, { 0.0, 0.0, 1.0 } },
			Known { { 90.0, 0.0 }, { 1.0, 0.0, 0.0 } },
			Known { { 0.0, 90.0 }, { 0.0, 1.0, 0.0 } }
		};

		for (const auto& [angles, direction] : known) {
			expectDirection(angles, direction, 1e-12);
		}

		expectDirection({ 142.0, 38.0 }, { 0.485, 0.616, -0.621 }, 1e-3);
	}

	TEST(DirectionMapping, RoundTrip) {
		for (auto azimuth = 0; azimuth < 360; azimuth += 7) {
			// The last step is cut to the upper end
			for (auto step = -85; step < 85 + 7; step += 7) {

				const auto elevation = std::min(step, 85);
				const auto angles = math::dvec2 { static_cast<f64>(azimuth), static_cast<f64>(elevation) };
				const auto result = anglesOf(directionOf(angles));
				EXPECT_NEAR(result.x, angles.x, 1e-9) << azimuth << ", " << elevation;
				EXPECT_NEAR(result.y, angles.y, 1e-9) << azimuth << ", " << elevation;
			}
		}
	}

	TEST(DirectionMapping, PolesGiveAzimuthZero) {
		const auto up = anglesOf({ 0.0, 1.0 + 1e-15, 0.0 });
		EXPECT_EQ(up.x, 0.0);
		EXPECT_EQ(up.y, 90.0);

		// A negative zero north would read as south without the pole case
		const auto down = anglesOf({ 0.0, -1.0 - 1e-15, -0.0 });
		EXPECT_EQ(down.x, 0.0);
		EXPECT_EQ(down.y, -90.0);
	}

	TEST(DirectionMapping, LevelHasNoNegativeZero) {
		EXPECT_FALSE(std::signbit(anglesOf({ 0.0, -0.0, 1.0 }).y));
	}

	TEST(DirectionMapping, AzimuthWraps) {
		EXPECT_EQ(wrappedAzimuth(360.0), 0.0);
		EXPECT_EQ(wrappedAzimuth(-10.0), 350.0);
		EXPECT_EQ(wrappedAzimuth(725.0), 5.0);
		EXPECT_EQ(wrappedAzimuth(-1e-15), 0.0);
		// Would show as "-0"
		EXPECT_FALSE(std::signbit(wrappedAzimuth(-0.0)));
	}

	TEST(DirectionMapping, PointOfTheMockup) {
		const auto point = directionPointOf({ 142.0, 38.0 });
		EXPECT_NEAR(point.offset.x, 0.485, 1e-3);
		EXPECT_NEAR(point.offset.y, 0.616, 1e-3);
		EXPECT_TRUE(point.front);

		// On the 64 px globe of the mockup, y down
		EXPECT_NEAR(32.0 + 28.0 * point.offset.x, 45.6, 0.05);
		EXPECT_NEAR(32.0 - 28.0 * point.offset.y, 14.8, 0.05);
	}

	TEST(DirectionMapping, NorthIsBehind) {
		const auto north = directionPointOf({ 0.0, 75.1 });
		EXPECT_NEAR(north.offset.x, 0.0, 1e-12);
		EXPECT_FALSE(north.front);

		const auto south = directionPointOf({ 180.0, -80.0 });
		EXPECT_NEAR(south.offset.x, 0.0, 1e-12);
		EXPECT_TRUE(south.front);

		EXPECT_TRUE(directionPointOf({ 90.0, 0.0 }).front);
		EXPECT_TRUE(directionPointOf({ 270.0, 0.0 }).front);
		EXPECT_TRUE(directionPointOf({ 0.0, 90.0 }).front);
	}

	TEST(DirectionMapping, PoleIgnoresTheAzimuth) {
		EXPECT_TRUE(sameDirection({ 142.0, 90.0 }, { 0.0, 90.0 }));
		EXPECT_FALSE(sameDirection({ 142.0, 89.0 }, { 0.0, 89.0 }));
		EXPECT_FALSE(sameDirection({ 30.0, 40.0 }, { 30.0, -40.0 }));

		// x differs by 5e-7 and by 2e-6
		EXPECT_TRUE(sameDirection({ 0.0, 0.0 }, { 2.9e-5, 0.0 }));
		EXPECT_FALSE(sameDirection({ 0.0, 0.0 }, { 1.15e-4, 0.0 }));
	}
}
