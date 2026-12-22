#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	TEST(TimestampInterval, CountsTicks) {
		EXPECT_EQ(timestampIntervalNs(10uLL, 30uLL, 64uL, 1.F), 20.0);
		EXPECT_EQ(timestampIntervalNs(10uLL, 30uLL, 64uL, 0.5F), 10.0);
	}

	TEST(TimestampInterval, WrapsAtTheValidBits) {
		EXPECT_EQ(timestampIntervalNs((1uLL << 36) - 5uLL, 3uLL, 36uL, 1.F), 8.0);
	}

	TEST(TimestampInterval, IgnoresBitsAboveTheValidBits) {
		EXPECT_EQ(timestampIntervalNs((1uLL << 40) | 10uLL, (1uLL << 50) | 30uLL, 36uL, 1.F), 20.0);
	}

	TEST(TimestampInterval, WrapsAtSixtyFourBits) {
		EXPECT_EQ(timestampIntervalNs(~0uLL - 4uLL, 3uLL, 64uL, 1.F), 8.0);
	}
}
