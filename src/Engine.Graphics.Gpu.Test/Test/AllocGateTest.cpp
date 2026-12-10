#include "../pch.h"

/**/

#include "../Harness/ExecutorGpu.hpp"

import Engine.Scheduler;
import std;

#if defined(HG_ALLOC_GATE)

import Engine.Memory.Gate;

using namespace hg::test::gpu;
using namespace hg::engine::memory;
using namespace hg;

static_assert(_ITERATOR_DEBUG_LEVEL == 0, "the gate tree is RelWithDebInfo; a differing iterator level clashes with the vendor binaries");

namespace {
	class AllocHookScope :
		public ::testing::Test {};

	class AllocHook :
		public ExecutorGpu {};

	/** Escapes the pointer so the allocation cannot be elided. */
	std::atomic<int*> sink { nullptr };

	void allocate(const std::size_t count_) {
		delete[] sink.exchange(new int[count_]);
	}
}

TEST_F(AllocHookScope, CountsOnlyInsideScope) {
	gate::resetCounts();

	delete sink.exchange(new int);
	EXPECT_EQ(gate::global().watchedAllocs, 0uLL);

	{
		auto scope = engine::scheduler::fiber::self::WatchScope {};
		delete sink.exchange(new int);
	}

	const auto counts = gate::global();
	EXPECT_EQ(counts.watchedAllocs, 1uLL);
	EXPECT_GE(counts.watchedBytes, 4uLL);
	EXPECT_EQ(gate::thisThread().watchedAllocs, 1uLL);
}

TEST_F(AllocHook, FollowsFiberAcrossYield) {
	gate::resetCounts();

	std::latch done { 2 };
	_scheduler->exec(
		engine::scheduler::task::make_task(
			[&done] {
				{
					auto scope = engine::scheduler::fiber::self::WatchScope {};
					for (auto i = 0uz; i < 10uz; ++i) {
						engine::scheduler::fiber::self::yield();
						allocate(4uz);
					}
				}

				done.count_down();
			}
		)
	);
	_scheduler->exec(
		engine::scheduler::task::make_task(
			[&done] {
				for (auto i = 0uz; i < 100uz; ++i) {
					allocate(4uz);
				}

				done.count_down();
			}
		)
	);

	done.wait();
	// assumes yield() itself does not allocate
	EXPECT_EQ(gate::global().watchedAllocs, 10uLL);
}

#else

TEST(AllocHook, SkippedWithoutGate) {
	GTEST_SKIP() << "built without HELIOGRIM_ALLOC_GATE";
}

#endif
