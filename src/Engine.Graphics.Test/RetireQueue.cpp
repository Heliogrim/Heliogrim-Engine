#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace GraphicsRetireQueue {
	namespace {
		// Fake timeline: the tests drive reserved and completed by hand.
		struct Fake {
			u64 reserved = 0uLL;
			u64 completed = 0uLL;
		};

		void extractAt(ref<RetireQueue> q_, const u64 reserved_, const u64 completed_) {
			q_.extract([&]() { return reserved_; }, completed_);
		}
	}

	TEST(RetireQueue, DrainRunsNestedDefers) {
		RetireQueue q {};
		u32 ran = 0u;
		q.defer([&]() {
			++ran;
			q.defer([&]() { ++ran; });
		});
		q.drain();
		EXPECT_EQ(ran, 2u);
		EXPECT_EQ(q.ran(), 2uLL);
	}

	TEST(RetireQueue, DrainAfterCloseRunsNestedDefersWithoutAssert) {
		RetireQueue q {};
		u32 ran = 0u;
		q.defer([&]() {
			++ran;
			q.defer([&]() { ++ran; });
		});
		q.close();
		q.drain();
		EXPECT_EQ(ran, 2u);
		EXPECT_EQ(q.ran(), 2uLL);
	}

	TEST(RetireQueue, DrainOwnerWaitsForInFlightBatch) {
		RetireQueue q {};
		std::atomic<bool> started { false };
		std::atomic<bool> release { false };
		std::atomic<bool> finished { false };
		std::atomic<bool> entered { false };
		q.defer([&]() {
			started = true;
			while (not release) {
				std::this_thread::yield();
			}
			finished = true;
		}, 7uLL);

		std::thread a { [&] { extractAt(q, 1, 1); } };
		while (not started) {
			std::this_thread::yield();
		}

		// The drain thread's own entry signals that it reached drain(7), past which only the in-flight batch is left to wait for.
		q.defer([&]() { entered = true; }, 7uLL);
		std::atomic<bool> drained { false };
		bool finishedAtReturn = false;
		std::thread b { [&] {
			q.drain(7uLL);
			finishedAtReturn = finished;
			drained = true;
		} };

		while (not entered) {
			std::this_thread::yield();
		}
		EXPECT_FALSE(drained);
		release = true;
		a.join();
		b.join();
		EXPECT_TRUE(drained);
		EXPECT_TRUE(finishedAtReturn);
	}

	TEST(RetireQueue, DrainingIsTrueOnlyInsideDrainOrAfterClose) {
		RetireQueue q {};
		EXPECT_FALSE(q.draining());

		auto during = false;
		q.defer([&]() { during = q.draining(); });
		q.drain();
		EXPECT_TRUE(during);
		EXPECT_FALSE(q.draining());

		q.close();
		EXPECT_TRUE(q.draining());
	}

	TEST(RetireQueue, DeferredRunsOnlyAfterTagCompletes) {
		RetireQueue q {};
		q.defer([]() {});

		extractAt(q, 5, 4);
		EXPECT_EQ(q.ran(), 0uLL);

		extractAt(q, 6, 5);
		EXPECT_EQ(q.ran(), 1uLL);
	}

	TEST(RetireQueue, StampWaitsForEarlierBegunFrames) {
		RetireQueue q {};
		u64 seenTag = 0uLL;
		q.observe([&](const u64 tag_, const u64) { seenTag = tag_; });

		const auto id = q.begin();
		q.defer([]() {});

		extractAt(q, 3, 3);
		EXPECT_EQ(q.ran(), 0uLL);

		q.end(id);
		extractAt(q, 4, 3);
		EXPECT_EQ(q.ran(), 0uLL);

		extractAt(q, 4, 4);
		EXPECT_EQ(q.ran(), 1uLL);
		EXPECT_EQ(seenTag, 4uLL);
	}

	TEST(RetireQueue, LaterBeginDoesNotDelayStamp) {
		RetireQueue q {};
		q.defer([]() {});
		[[maybe_unused]] const auto open = q.begin();

		extractAt(q, 2, 2);
		EXPECT_EQ(q.ran(), 1uLL);
	}

	TEST(RetireQueue, SkippedValueIsPassedByLaterCompletion) {
		RetireQueue q {};
		q.defer([]() {});
		extractAt(q, 3, 2);
		EXPECT_EQ(q.ran(), 0uLL);

		// value 3 never signals; 4 does
		extractAt(q, 4, 4);
		EXPECT_EQ(q.ran(), 1uLL);
	}

	TEST(RetireQueue, HeadOnlyPopKeepsOrder) {
		RetireQueue q {};
		Vector<int> order {};

		q.defer([&]() { order.push_back(1); });
		extractAt(q, 1, 0);
		q.defer([&]() { order.push_back(2); });
		extractAt(q, 2, 0);
		q.defer([&]() { order.push_back(3); });
		extractAt(q, 3, 0);
		EXPECT_TRUE(order.empty());

		extractAt(q, 3, 3);
		ASSERT_EQ(order.size(), 3uz);
		EXPECT_EQ(order[0], 1);
		EXPECT_EQ(order[1], 2);
		EXPECT_EQ(order[2], 3);
	}

	TEST(RetireQueue, DrainRunsAll) {
		RetireQueue q {};
		const auto id = q.begin();
		q.defer([]() {});
		q.defer([]() {});
		extractAt(q, 9, 0);
		q.defer([]() {});

		q.drain();
		EXPECT_EQ(q.ran(), 3uLL);
		EXPECT_EQ(q.deferred(), 3uLL);
		q.end(id);
	}

	TEST(RetireQueue, DrainOwnerRunsOnlyOwn) {
		RetireQueue q {};
		q.defer([]() {}, 7uLL);
		q.defer([]() {}, 9uLL);
		extractAt(q, 4, 0);
		q.defer([]() {}, 7uLL);
		q.defer([]() {}, 9uLL);

		q.drain(7uLL);
		EXPECT_EQ(q.ran(), 2uLL);

		q.drain();
		EXPECT_EQ(q.ran(), 4uLL);
	}

	TEST(RetireQueue, DeferAfterCloseRunsImmediately) {
		#if defined(_DEBUG) && not defined(NDEBUG)
		GTEST_SKIP() << "assertd aborts in debug";
		#endif
		RetireQueue q {};
		q.close();

		bool ran = false;
		q.defer([&]() { ran = true; });
		EXPECT_TRUE(ran);
	}

	TEST(RetireQueue, ThrowingItemDoesNotSkipBatch) {
		RetireQueue q {};
		bool second = false;
		q.defer([]() { throw std::runtime_error("item"); });
		q.defer([&]() { second = true; });

		EXPECT_THROW(extractAt(q, 1, 1), std::runtime_error);
		EXPECT_TRUE(second);
		EXPECT_EQ(q.ran(), 2uLL);
	}

	TEST(RetireQueue, ThrowingItemDoesNotSkipDrain) {
		RetireQueue q {};
		bool second = false;
		q.defer([]() { throw std::runtime_error("item"); });
		q.defer([&]() { second = true; });

		EXPECT_THROW(q.drain(), std::runtime_error);
		EXPECT_TRUE(second);
		EXPECT_EQ(q.ran(), 2uLL);
	}

	namespace {
		struct FakeCow final :
			engine::resource::CopyOnWriteBase {
			bool result = false;
			int calls = 0;

			bool publish() override {
				++calls;
				return result;
			}
		};
	}

	TEST(RetireQueue, PublishAllKeepsEntryUntilPublished) {
		RetireQueue q {};
		FakeCow cow {};
		q.staged(&cow);

		q.publishAll();
		q.publishAll();
		EXPECT_EQ(cow.calls, 2);

		cow.result = true;
		q.publishAll();
		EXPECT_EQ(cow.calls, 3);

		q.publishAll();
		EXPECT_EQ(cow.calls, 3);
	}

	TEST(RetireQueue, StagedTwiceKeepsOneEntry) {
		RetireQueue q {};
		FakeCow cow {};
		cow.result = true;
		q.staged(&cow);
		q.staged(&cow);

		q.publishAll();
		EXPECT_EQ(cow.calls, 1);
	}

	TEST(RetireQueue, UnstagedRemovesEntry) {
		RetireQueue q {};
		FakeCow cow {};
		q.staged(&cow);
		q.unstaged(&cow);

		q.publishAll();
		EXPECT_EQ(cow.calls, 0);
	}

	TEST(RetireQueue, StressDeferFromThreadsUnderExtract) {
		constexpr u64 threads = 4uLL;
		constexpr u64 perThread = 10'000uLL;

		RetireQueue q {};
		// reservedOf[k] = timeline value reserved by frame k (max = not yet); frame ids start at 1.
		constexpr u64 maxFrames = 1uLL << 22;
		auto reservedOf = std::make_unique<std::atomic<u64>[]>(maxFrames);
		for (u64 i = 0; i < maxFrames; ++i) {
			reservedOf[i].store(~0uLL);
		}
		std::atomic<u64> newestBegun { 0uLL };
		std::atomic<u64> reserved { 0uLL };
		// Written and read by the tick thread only: every item runs inside extract/drain there.
		u64 completed = 0uLL;
		std::atomic<u64> early { 0uLL };
		std::atomic<u64> doubleRun { 0uLL };
		std::atomic<bool> done { false };

		Vector<std::thread> workers {};
		for (u64 t = 0; t < threads; ++t) {
			workers.emplace_back(
				[&]() {
					for (u64 i = 0; i < perThread; ++i) {
						// Read before defer: <= the frame id defer records, so the check below is sound.
						const auto newest = newestBegun.load();
						auto flag = make_sptr<std::atomic<bool>>(false);
						q.defer(
							[&, newest, flag]() {
								// Frame `newest` (or later) may have read the item: its value must have completed.
								if (newest > 0uLL && completed < reservedOf[newest].load()) {
									early.fetch_add(1uLL);
								}
								if (flag->exchange(true)) {
									doubleRun.fetch_add(1uLL);
								}
							}
						);
					}
				}
			);
		}

		std::thread tick {
			[&]() {
				// Frames overlap: frame k+1 begins before frame k ends, and extract runs while it is open and
				// still unreserved (the window an m2 stamp bug needs: tag below the frame's later value).
				const auto first = q.begin();
				reservedOf[first].store(reserved.fetch_add(1uLL) + 1uLL);
				newestBegun.store(first);

				auto prev = first;
				while (not done.load() and prev + 1uLL < maxFrames) {
					const auto next = q.begin();
					newestBegun.store(next);

					const auto r = reserved.load();
					completed = r > 2uLL ? r - 2uLL : 0uLL;
					q.extract([&]() { return reserved.load(); }, completed);

					reservedOf[next].store(reserved.fetch_add(1uLL) + 1uLL);
					q.end(prev);
					prev = next;
				}
				q.end(prev);
			}
		};

		for (auto& w : workers) {
			w.join();
		}
		done.store(true);
		tick.join();

		// Device idle: everything completes.
		completed = reserved.load();
		q.drain();

		EXPECT_EQ(early.load(), 0uLL);
		EXPECT_EQ(doubleRun.load(), 0uLL);
		EXPECT_EQ(q.deferred(), threads * perThread);
		EXPECT_EQ(q.ran(), threads * perThread);
	}
}
