#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	TEST(CameraFrustum, NearAndFarPlaneMatchTheDepthRange) {
		auto frustum = CameraFrustum {};
		frustum.update(math::perspective(1.F, 1.F, 10.F, 100.F));

		EXPECT_TRUE(frustum.checkSpherical({ 0.F, 0.F, -10.5F }, .1F));
		EXPECT_TRUE(frustum.checkSpherical({ 0.F, 0.F, -99.5F }, .1F));
		// a plane for depth -w..w would sit near 5.3 and keep this one
		EXPECT_FALSE(frustum.checkSpherical({ 0.F, 0.F, -7.F }, .1F));
		EXPECT_FALSE(frustum.checkSpherical({ 0.F, 0.F, -101.F }, .1F));
	}

	TEST(CameraFrustum, PlanesAreNormalisedAndPointInwards) {
		auto frustum = CameraFrustum {};
		frustum.update(math::perspective(1.F, 1.F, 10.F, 100.F));
		for (const auto& plane : frustum.planes()) {
			EXPECT_NEAR(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z, 1.F, 1e-5F);
			EXPECT_GT(plane.z * -50.F + plane.w, 0.F);
		}
	}

	TEST(CameraFrustum, InfiniteReversedDepthAcceptsEveryDistance) {
		// clip z is always the near distance, clip w is -z
		auto projection = math::mat4 { 1.F };
		projection[2] = math::vec4 { 0.F, 0.F, 0.F, -1.F };
		projection[3] = math::vec4 { 0.F, 0.F, 1.F, 0.F };
		auto frustum = CameraFrustum {};
		frustum.update(projection);

		for (const auto& plane : frustum.planes()) {
			EXPECT_TRUE(std::isfinite(plane.x) && std::isfinite(plane.y) && std::isfinite(plane.z) && std::isfinite(plane.w));
		}
		EXPECT_TRUE(frustum.checkSpherical({ 0.F, 0.F, -1e6F }, .1F));
		EXPECT_FALSE(frustum.checkSpherical({ 0.F, 0.F, -.5F }, .1F));
	}
}
