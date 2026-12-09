#include "pch.h"

/**/

import std;
import Engine.Common;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	TEST(Clock, CalibratedTscWithinOnePercentOfQpc) {
		const auto info = calibrate(hasInvariantTsc());

		// Back-to-back reads at both ends; keep the best of 3 so preemption is not counted as error.
		auto best = 1.0;
		for (auto attempt = 0; attempt < 3; ++attempt) {
			const auto t0 = now();
			const auto s0 = std::chrono::steady_clock::now();
			std::this_thread::sleep_for(std::chrono::milliseconds { 100 });
			const auto s1 = std::chrono::steady_clock::now();
			const auto t1 = now();

			const auto viaClock = static_cast<double>(t1 - t0) * 1e9 / static_cast<double>(info.ticksPerSecond);
			const auto viaRef = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(s1 - s0).count());
			best = std::min(best, std::abs(viaClock - viaRef) / viaRef);
		}
		EXPECT_LT(best, 0.01);
	}

	TEST(Clock, FallbackWhenNotInvariant) {
		const auto info = calibrate(false);
		EXPECT_EQ(info.kind, ClockKind::eQpc);
		EXPECT_GT(info.ticksPerSecond, 0uz);
		EXPECT_GT(info.startUtcNs, 0uz);

		const auto a = now();
		const auto b = now();
		EXPECT_GE(b, a);

		(void)calibrate(hasInvariantTsc());
	}
}
