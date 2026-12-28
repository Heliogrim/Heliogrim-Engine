#include "pch.h"

/**/

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace hg::test {
	TEST(ChangeNumbers, AdvanceReturnsClosedNumber) {
		auto clock = ChangeClock {};
		const auto before = clock.now();

		const auto closed = clock.advance();

		EXPECT_EQ(closed, before);
		EXPECT_EQ(clock.now().value, before.value + 1uLL);
	}

	TEST(ChangeNumbers, FirstNumberIsNewerThanZero) {
		const auto clock = ChangeClock {};

		const auto changed = static_cast<u32>(clock.now().value);

		EXPECT_TRUE(isNewer(changed, ChangeNumber { 0uLL }, clock.now()));
	}

	TEST(ChangeNumbers, NewerComparesByAge) {
		constexpr auto now = ChangeNumber { 100uLL };

		EXPECT_TRUE(isNewer(50u, ChangeNumber { 49uLL }, now));
		EXPECT_FALSE(isNewer(50u, ChangeNumber { 50uLL }, now));
	}

	TEST(ChangeNumbers, NewerSurvivesWrap) {
		constexpr auto wrap = 1uLL << 32u;
		constexpr auto now = ChangeNumber { wrap + 5uLL };

		EXPECT_TRUE(isNewer(3u, ChangeNumber { wrap - 10uLL }, now));
		EXPECT_FALSE(isNewer(0xFFFFFFF0u, ChangeNumber { wrap + 1uLL }, now));
	}

	TEST(ChangeNumbers, ReaderBehindAWrapMissesNothing) {
		constexpr auto now = ChangeNumber { (1uLL << 32u) + 5uLL };

		EXPECT_TRUE(isNewer(1u, ChangeNumber { 3uLL }, now));
	}

	TEST(ChangeNumbers, UnchangedIsNeverNewer) {
		constexpr auto now = ChangeNumber { 100uLL };

		const auto changed = unchangedAt(now);

		EXPECT_FALSE(isNewer(changed, ChangeNumber { 0uLL }, now));
		EXPECT_FALSE(isNewer(changed, ChangeNumber { now.value - 1uLL }, now));
	}
}
