#include "pch.h"

/**/

import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;

// Mirrors the condition in Engine.Scheduler/Fiber/Watch.hpp; a header with a #define stays out of the module.
#if not defined(NDEBUG) || defined(HG_ALLOC_GATE)

namespace SchedulerModule {
	TEST(FiberWatch, PlainThreadFallback) {
		EXPECT_FALSE(fiber::self::watching());
		{
			auto outer = fiber::self::WatchScope {};
			EXPECT_TRUE(fiber::self::watching());
			{
				auto inner = fiber::self::WatchScope {};
				EXPECT_TRUE(fiber::self::watching());
			}
			EXPECT_TRUE(fiber::self::watching());
		}
		EXPECT_FALSE(fiber::self::watching());
	}

	TEST(FiberWatch, ScopeFollowsFiberAcrossYield) {
		structuredRuntimeTest(
			2uL,
			[](nmpt<engine::Scheduler> s_) {
				std::atomic_flag done {};
				std::atomic_bool allWatched { true };
				std::atomic_bool moved { false };
				s_->exec(
					task::make_task(
						[&] {
							EXPECT_EQ(fiber::self::current()->watchDepth, 0uL);
							auto scope = fiber::self::WatchScope {};
							EXPECT_EQ(fiber::self::current()->watchDepth, 1uL);
							const auto first = thread::self::getIdx();
							for (u32 i = 0; i < 50; ++i) {
								fiber::self::yield();
								if (not fiber::self::watching()) {
									allWatched = false;
								}
								if (thread::self::getIdx() != first) {
									moved = true;
								}
							}
							EXPECT_EQ(fiber::self::current()->watchDepth, 1uL);
							done.test_and_set();
							done.notify_one();
						}
					)
				);
				done.wait(false);
				EXPECT_TRUE(allWatched.load());
				std::println("worker changed: {}", moved.load());
			}
		);
	}

	TEST(FiberWatch, SiblingTaskNotWatched) {
		structuredRuntimeTest(
			1uL,
			[](nmpt<engine::Scheduler> s_) {
				std::atomic_flag aIn {};
				std::atomic_flag release {};
				std::atomic_flag aDone {};
				std::atomic_flag bDone {};
				std::atomic_bool bWatching { true };
				s_->exec(
					task::make_task(
						[&] {
							auto scope = fiber::self::WatchScope {};
							aIn.test_and_set();
							aIn.notify_one();
							while (not release.test()) {
								fiber::self::yield();
							}
							aDone.test_and_set();
							aDone.notify_one();
						}
					)
				);
				aIn.wait(false);
				s_->exec(
					task::make_task(
						[&] {
							bWatching = fiber::self::watching();
							bDone.test_and_set();
							bDone.notify_one();
						}
					)
				);
				bDone.wait(false);
				release.test_and_set();
				aDone.wait(false);
				EXPECT_FALSE(bWatching.load());
			}
		);
	}
}

#endif
