#include "pch.h"

/**/

import Engine.Common;
import Engine.Core;
import std;

using namespace hg::engine::core;
using namespace hg;

namespace hg::test {
	TEST(Timing, DeltaTimeIsInSeconds) {

		using clock = std::chrono::high_resolution_clock;

		const auto outerBegin = clock::now();
		auto timing = Timing {};

		const auto innerBegin = clock::now();
		std::this_thread::sleep_for(std::chrono::milliseconds { 2 });
		const auto inner = std::chrono::duration<f32> { clock::now() - innerBegin }.count();

		timing.updateTimings();
		const auto outer = std::chrono::duration<f32> { clock::now() - outerBegin }.count();

		// the timing cuts to whole microseconds
		constexpr auto tolerance = 1e-6F;
		const auto delta = Timing::getDeltaTime(std::chrono::seconds {});
		EXPECT_GE(delta, inner - tolerance);
		EXPECT_LE(delta, outer + tolerance);
		EXPECT_EQ(delta, Timing::getDeltaTime());
	}
}
