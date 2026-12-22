#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	TEST(Text, VerticalAlignOffsetMiddleCentresBlock) {
		EXPECT_FLOAT_EQ(Text::verticalAlignOffset(TextAlign::eMiddleLeft, 20.F, 13.F), 3.5F);
	}

	TEST(Text, VerticalAlignOffsetBottomPinsBlock) {
		EXPECT_FLOAT_EQ(Text::verticalAlignOffset(TextAlign::eBottomLeft, 20.F, 13.F), 7.F);
	}

	TEST(Text, VerticalAlignOffsetTopIsZero) {
		EXPECT_FLOAT_EQ(Text::verticalAlignOffset(TextAlign::eTopLeft, 20.F, 13.F), 0.F);
	}

	TEST(Text, VerticalAlignOffsetMiddleCanBeNegative) {
		EXPECT_FLOAT_EQ(Text::verticalAlignOffset(TextAlign::eMiddleLeft, 10.F, 13.F), -1.5F);
	}

	TEST(Text, DescenderOverflowCoversAutoHeightLine) {
		EXPECT_NEAR(Text::descenderOverflow(13.F, 0.F, 10.833333F, 3.25F), 1.0833333F, 1e-5F);
	}

	TEST(Text, DescenderOverflowCappedAtDescentForTallContent) {
		EXPECT_FLOAT_EQ(Text::descenderOverflow(13.F, 0.F, 10.833333F + 4.F * 13.F, 3.25F), 3.25F);
	}

	TEST(Text, DescenderOverflowZeroWhenInkFits) {
		EXPECT_FLOAT_EQ(Text::descenderOverflow(20.F, 3.5F, 10.833F, 3.25F), 0.F);
	}
}
