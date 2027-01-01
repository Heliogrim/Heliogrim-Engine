#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	TEST(CascadeSplits, EngineKeepsItsDepths) {
		const auto shadow = computeDirectionalCascades(
			math::mat4::make_identity(),
			math::perspective(glm::radians(70.F), 1.F, 0.5F, 100.F),
			math::fvec3 { 0.F, -1.F, 0.F }
		);

		EXPECT_EQ(shadow.cascadeDepth[0], 2.10558033F);
		EXPECT_EQ(shadow.cascadeDepth[1], 5.86653042F);
		EXPECT_EQ(shadow.cascadeDepth[2], 16.3741531F);
		EXPECT_EQ(shadow.cascadeDepth[3], 48.F);
	}

	TEST(CascadeSplits, LambdaBlendsLinearAndLog) {
		constexpr f32 linear[] { 80.375F, 160.25F, 240.125F, 320.F };
		constexpr f32 logarithmic[] { 2.515F, 12.649F, 63.622F, 320.F };
		constexpr f32 half[] { 41.445F, 86.450F, 151.873F, 320.F };

		for (auto i = 0u; i < 4u; ++i) {
			EXPECT_NEAR(cascadeSplitDepth(0.5F, 320.F, 0.F, i, 4u), linear[i], 1e-2F);
			EXPECT_NEAR(cascadeSplitDepth(0.5F, 320.F, 1.F, i, 4u), logarithmic[i], 1e-2F);
			EXPECT_NEAR(cascadeSplitDepth(0.5F, 320.F, .5F, i, 4u), half[i], 1e-2F);
		}
	}
}
