#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace GraphicsModule {
	TEST(VkSwapchainDeathTest, MoreThanTwoImagesPanics) {
		VkSwapchain sc {};
		EXPECT_DEATH(sc.setDesiredImages(3uL), "");
	}
}
