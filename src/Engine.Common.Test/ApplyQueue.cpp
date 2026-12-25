#include "pch.h"

/**/

import Engine.Common;

using namespace hg;
using namespace hg::concurrent;

namespace hg::test {
	TEST(ApplyQueue, AppliesInSubmitOrder) {
		auto queue = ApplyQueue<int> {};
		EXPECT_TRUE(queue.submit(1));
		EXPECT_TRUE(queue.submit(2));
		EXPECT_TRUE(queue.submit(3));
		EXPECT_TRUE(queue.pending());

		auto applied = std::vector<int> {};
		queue.apply([&](mref<int> change_) { applied.push_back(change_); });
		EXPECT_EQ(applied, (std::vector<int> { 1, 2, 3 }));
		EXPECT_FALSE(queue.pending());
	}

	TEST(ApplyQueue, SubmitWhileApplyingLandsInNextApply) {
		auto queue = ApplyQueue<int> {};
		EXPECT_TRUE(queue.submit(1));

		auto first = std::vector<int> {};
		queue.apply(
			[&](mref<int> change_) {
				first.push_back(change_);
				EXPECT_TRUE(queue.submit(2));
			}
		);
		EXPECT_EQ(first, (std::vector<int> { 1 }));
		EXPECT_TRUE(queue.pending());

		auto second = std::vector<int> {};
		queue.apply([&](mref<int> change_) { second.push_back(change_); });
		EXPECT_EQ(second, (std::vector<int> { 2 }));
	}

	TEST(ApplyQueue, ThrowingCallbackReleasesTheBatch) {
		auto queue = ApplyQueue<sptr<int>> {};
		auto refs = std::vector<wptr<int>> {};
		for (auto i = 0; i < 3; ++i) {
			auto change = make_sptr<int>(i);
			refs.emplace_back(change);
			EXPECT_TRUE(queue.submit(std::move(change)));
		}

		const auto throwOnFirst = [](mref<sptr<int>> change_) {
			if (*change_ == 0) {
				throw std::runtime_error("apply");
			}
		};
		EXPECT_THROW(queue.apply(throwOnFirst), std::runtime_error);
		for (const auto& entry : refs) {
			EXPECT_TRUE(entry.expired());
		}
		EXPECT_FALSE(queue.pending());

		auto calls = 0;
		queue.apply([&](mref<sptr<int>>) { ++calls; });
		EXPECT_EQ(calls, 0);
	}

	TEST(ApplyQueue, PendingFallsAfterTheBatchIsDestroyed) {
		auto queue = ApplyQueue<sptr<void>> {};
		auto recorded = false;
		const auto probe = [&] { return sptr<void> { nullptr, [&](ptr<void>) { recorded = queue.pending(); } }; };

		EXPECT_TRUE(queue.submit(probe()));
		queue.apply([](mref<sptr<void>>) {});
		EXPECT_TRUE(recorded);
		EXPECT_FALSE(queue.pending());

		recorded = false;
		EXPECT_TRUE(queue.submit(probe()));
		queue.discard();
		EXPECT_TRUE(recorded);
		EXPECT_FALSE(queue.pending());
	}

	TEST(ApplyQueue, RefusedSubmitLeavesTheChangeWithTheCaller) {
		auto queue = ApplyQueue<uptr<int>> {};
		queue.close([](mref<uptr<int>>) {});

		auto change = make_uptr<int>(1);
		EXPECT_FALSE(queue.submit(std::move(change)));
		EXPECT_NE(change, nullptr);
		EXPECT_FALSE(queue.pending());
	}

	TEST(ApplyQueue, CloseAppliesTheRest) {
		auto queue = ApplyQueue<int> {};
		EXPECT_TRUE(queue.submit(1));
		EXPECT_TRUE(queue.submit(2));

		auto applied = std::vector<int> {};
		queue.close([&](mref<int> change_) { applied.push_back(change_); });
		EXPECT_EQ(applied, (std::vector<int> { 1, 2 }));
		EXPECT_FALSE(queue.pending());
	}

	TEST(ApplyQueue, DiscardInsideApplyFinishesTheBatch) {
		auto queue = ApplyQueue<int> {};
		EXPECT_TRUE(queue.submit(1));
		EXPECT_TRUE(queue.submit(2));

		auto applied = std::vector<int> {};
		const auto each = [&](mref<int> change_) {
			applied.push_back(change_);
			if (change_ == 1) {
				EXPECT_TRUE(queue.submit(3));
				queue.discard();
				EXPECT_TRUE(queue.pending());
			}
		};

		queue.apply(each);
		EXPECT_EQ(applied, (std::vector<int> { 1, 2 }));
		EXPECT_FALSE(queue.pending());

		EXPECT_FALSE(queue.submit(4));
		queue.apply(each);
		EXPECT_EQ(applied, (std::vector<int> { 1, 2 }));
	}

	TEST(ApplyQueue, NestedApplyDies) {
		#if defined(NDEBUG)
		GTEST_SKIP() << "assertd is a no-op in release";
		#endif

		auto queue = ApplyQueue<int> {};
		EXPECT_TRUE(queue.submit(1));
		EXPECT_DEATH(queue.apply([&](mref<int>) { queue.apply([](mref<int>) {}); }), "");
	}

	TEST(ApplyQueue, ManySubmittersKeepTheirOwnOrder) {
		constexpr auto submitters = std::size_t { 4 };
		constexpr auto changes = 10'000;

		auto queue = ApplyQueue<std::pair<std::size_t, int>> {};
		auto finished = std::atomic_size_t { 0 };
		auto next = std::array<int, submitters> {};
		auto outOfOrder = 0;
		const auto each = [&](mref<std::pair<std::size_t, int>> change_) {
			outOfOrder += change_.second != next[change_.first];
			next[change_.first] = change_.second + 1;
		};

		auto threads = std::vector<std::jthread> {};
		for (auto thread = std::size_t { 0 }; thread < submitters; ++thread) {
			threads.emplace_back(
				[&, thread] {
					for (auto index = 0; index < changes; ++index) {
						EXPECT_TRUE(queue.submit({ thread, index }));
					}
					++finished;
				}
			);
		}

		while (finished.load() < submitters || queue.pending()) {
			queue.apply(each);
		}

		EXPECT_EQ(outOfOrder, 0);
		for (const auto count : next) {
			EXPECT_EQ(count, changes);
		}
	}

	TEST(ApplyQueue, CloseRacesSubmit) {
		auto queue = ApplyQueue<int> {};
		auto accepted = std::atomic_size_t { 0 };
		auto applied = std::size_t { 0 };

		auto threads = std::vector<std::jthread> {};
		for (auto thread = 0; thread < 4; ++thread) {
			threads.emplace_back(
				[&] {
					while (queue.submit(1)) {
						++accepted;
					}
				}
			);
		}

		while (accepted.load() < 1'000) {
			std::this_thread::yield();
		}

		queue.close([&](mref<int>) { ++applied; });
		threads.clear();

		EXPECT_EQ(applied, accepted.load());
		EXPECT_FALSE(queue.pending());
	}
}
