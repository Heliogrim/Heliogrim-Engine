#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	TEST(UiQueue, DrainRunsInPostOrder) {
		auto queue = UiQueue {};
		auto log = String {};
		queue.post([&] { log += "a"; });
		queue.post([&] { log += "b"; });
		queue.post([&] { log += "c"; });
		queue.drain();
		EXPECT_EQ(log, "abc");
	}

	TEST(UiQueue, PostDuringDrainRunsNextDrain) {
		auto queue = UiQueue {};
		auto count = 0;
		queue.post([&] {
			queue.post([&] { ++count; });
		});
		queue.drain();
		EXPECT_EQ(count, 0);
		queue.drain();
		EXPECT_EQ(count, 1);
	}

	TEST(UiQueue, PostFromThreadsKeepsPerThreadOrder) {
		auto queue = UiQueue {};
		auto log = Vector<std::pair<int, int>> {};
		{
			auto threads = Vector<std::jthread> {};
			for (auto t = 0; t < 4; ++t) {
				threads.emplace_back(
					[&queue, &log, t] {
						for (auto i = 0; i < 1000; ++i) {
							queue.post([&log, t, i] { log.emplace_back(t, i); });
						}
					}
				);
			}
		}
		queue.drain();
		ASSERT_EQ(log.size(), 4000uz);
		auto last = std::array<int, 4> { -1, -1, -1, -1 };
		for (const auto& [t, i] : log) {
			EXPECT_GT(i, last[t]);
			last[t] = i;
		}
	}

	TEST(UiQueue, TickerRunsEveryDrain) {
		auto queue = UiQueue {};
		auto log = String {};
		std::ignore = queue.addTicker([&] { log += "t"; });
		queue.post([&] { log += "p"; });
		queue.drain();
		queue.drain();
		EXPECT_EQ(log, "ptt");
	}

	TEST(UiQueue, RemovedTickerStops) {
		auto queue = UiQueue {};
		auto count = 0;
		const auto id = queue.addTicker([&] { ++count; });
		queue.drain();
		queue.removeTicker(id);
		queue.drain();
		EXPECT_EQ(count, 1);
	}

	TEST(UiQueue, ClearDropsPendingAndTickers) {
		auto queue = UiQueue {};
		auto count = 0;
		std::ignore = queue.addTicker([&] { ++count; });
		queue.post([&] { ++count; });
		queue.clear();
		queue.drain();
		EXPECT_EQ(count, 0);
	}

	TEST(UiQueue, PostAfterClearIsDropped) {
		auto queue = UiQueue {};
		auto count = 0;
		queue.clear();
		queue.post([&] { ++count; });
		EXPECT_EQ(queue.addTicker([&] { ++count; }), 0uLL);
		queue.drain();
		EXPECT_EQ(count, 0);
	}

	TEST(UiQueue, ClearFromPostedCallbackDoesNotDeadlock) {
		auto queue = UiQueue {};
		auto ran = String {};
		queue.post([&] {
			ran += "A";
			queue.post([&] { ran += "C"; });
			queue.clear();
		});
		queue.post([&] { ran += "B"; });
		queue.drain();
		queue.post([&] { ran += "D"; });
		queue.drain();
		EXPECT_EQ(ran, "AB");
	}

	TEST(UiQueue, ClearWaitsForRunningDrain) {
		auto queue = UiQueue {};
		auto entered = std::latch { 1 };
		auto release = std::latch { 1 };
		auto tickerDone = std::atomic_bool { false };
		auto clearedAfterTicker = std::atomic_bool { false };

		std::ignore = queue.addTicker(
			[&] {
				entered.count_down();
				release.wait();
				tickerDone = true;
			}
		);

		auto blocked = std::atomic_bool { false };
		auto released = std::atomic_bool { false };
		const auto releaseOnce = [&] {
			if (not released.exchange(true)) {
				release.count_down();
			}
		};
		// clear() reports that it found the drain running; only then is the ticker released, so a clear() that does not wait is caught deterministically.
		queue.onClearBlocked = [&] {
			blocked = true;
			releaseOnce();
		};

		auto cleared = std::promise<void> {};
		auto clearedFuture = cleared.get_future();
		auto drainer = std::jthread { [&] { queue.drain(); } };
		entered.wait();
		auto clearer = std::jthread {
			[&] {
				queue.clear();
				clearedAfterTicker = tickerDone.load();
				cleared.set_value();
			}
		};
		EXPECT_EQ(clearedFuture.wait_for(std::chrono::seconds { 5 }), std::future_status::ready);
		// A clear() that never reports blocking leaves the ticker parked; free it so the test fails instead of hanging.
		releaseOnce();
		clearer.join();
		drainer.join();
		EXPECT_TRUE(blocked.load());
		EXPECT_TRUE(clearedAfterTicker.load());
	}
}
