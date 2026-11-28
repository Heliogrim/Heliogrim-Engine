#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics.RenderGraph.Renderer;

using namespace hg;
using namespace hg::engine::render::graph;

namespace RenderGraph {
	TEST(FrameTimes, MedianIsPerRingAndEmptyUntilPushed) {
		auto times = FrameTimes {};
		EXPECT_EQ(times.p50(), 0uLL);
		EXPECT_EQ(times.size(), 0uz);

		for (auto i = 1uz; i <= 5uz; ++i) {
			times.push(i * 100uLL);
		}

		EXPECT_EQ(times.size(), 5uz);
		EXPECT_EQ(times.p50(), 300uLL);

		// 120 pushes of 1..120, then 1000 x60 evicts the oldest 60: ring holds 61..120 and sixty 1000s
		auto wrapped = FrameTimes {};
		for (auto i = 1uz; i <= 120uz; ++i) {
			wrapped.push(i);
		}

		EXPECT_EQ(wrapped.p50(), 61uLL);
		for (auto i = 0uz; i < 60uz; ++i) {
			wrapped.push(1000uLL);
		}

		EXPECT_EQ(wrapped.size(), 120uz);
		// sorted: 61..120 (60 values) then 1000s; index 60 is the first 1000
		EXPECT_EQ(wrapped.p50(), 1000uLL);

		// 61 pushes of 1 overwrite slots 60..119 and then slot 0 (a 1000): 61 ones, 59 thousands
		for (auto i = 0uz; i < 61uz; ++i) {
			wrapped.push(1uLL);
		}

		EXPECT_EQ(wrapped.size(), 120uz);
		EXPECT_EQ(wrapped.p50(), 1uLL);
	}
}
