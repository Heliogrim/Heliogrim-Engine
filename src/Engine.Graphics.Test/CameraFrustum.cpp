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
}
