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
		const auto changed = static_cast<StoredNumber>(clock.now().value);
		EXPECT_TRUE(isNewer(changed, ChangeNumber { 0uLL }, clock.now()));
	}

	TEST(ChangeNumbers, NewerComparesByAge) {
		constexpr auto now = ChangeNumber { 100uLL };
		EXPECT_TRUE(isNewer(50u, ChangeNumber { 49uLL }, now));
		EXPECT_FALSE(isNewer(50u, ChangeNumber { 50uLL }, now));
	}

	TEST(ChangeNumbers, NewerSurvivesWrap) {
		constexpr auto wrap = 1uLL << (8u * sizeof(StoredNumber));
		constexpr auto now = ChangeNumber { wrap + 5uLL };
		EXPECT_TRUE(isNewer(3u, ChangeNumber { wrap - 10uLL }, now));
		EXPECT_FALSE(isNewer(static_cast<StoredNumber>(wrap - 16uLL), ChangeNumber { wrap + 1uLL }, now));
	}

	TEST(ChangeNumbers, UnchangedIsNewerOnlyBeyondTheWindow) {
		constexpr auto now = ChangeNumber { 100'000uLL };
		const auto changed = unchangedAt(now);
		EXPECT_FALSE(isNewer(changed, ChangeNumber { now.value - 1uLL }, now));
		EXPECT_FALSE(isNewer(changed, ChangeNumber { now.value - changeWindow - 1uLL }, now));
		EXPECT_TRUE(isNewer(changed, ChangeNumber { now.value - changeWindow - 2uLL }, now));
		EXPECT_TRUE(isNewer(changed, ChangeNumber { 0uLL }, now));
	}
}
