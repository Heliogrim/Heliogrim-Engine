#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		constexpr auto testDomain = DomainId { 3u };

		[[nodiscard]] Handle key(const u64 uid_, const u32 slot_);
	}

	TEST(DeferredSparseSet, InvisibleUntilMerge) {
		auto deferred = DeferredSparseSet { testDomain, 2u };
		const auto h = key(1uL, 4u);

		{
			auto writer = deferred.claim(0u);
			writer.push(SetOp { h, 0u, true });
		}
		EXPECT_FALSE(deferred.set().contains(h));
		EXPECT_EQ(deferred.merge(), 1u);
		EXPECT_TRUE(deferred.set().contains(h));
	}

	TEST(DeferredSparseSet, LastOrderWins) {
		const auto h = key(1uL, 4u);
		for (const auto swapped : { false, true }) {
			auto deferred = DeferredSparseSet { testDomain, 2u };
			{
				auto a = deferred.claim(swapped ? 1u : 0u);
				auto b = deferred.claim(swapped ? 0u : 1u);
				a.push(SetOp { h, 5u, true });
				b.push(SetOp { h, 3u, false });
			}
			deferred.merge();
			EXPECT_TRUE(deferred.set().contains(h));
		}

		// Reverse: a member whose erase is the later op must leave, although an insert is also pending.
		for (const auto swapped : { false, true }) {
			auto deferred = DeferredSparseSet { testDomain, 2u };
			{
				auto w = deferred.claim(0u);
				w.push(SetOp { h, 0u, true });
			}
			deferred.merge();
			ASSERT_TRUE(deferred.set().contains(h));
			{
				auto a = deferred.claim(swapped ? 1u : 0u);
				auto b = deferred.claim(swapped ? 0u : 1u);
				a.push(SetOp { h, 3u, true });
				b.push(SetOp { h, 5u, false });
			}
			deferred.merge();
			EXPECT_FALSE(deferred.set().contains(h));
		}
	}

	TEST(DeferredSparseSet, SlotReuseInOneMerge) {
		auto deferred = DeferredSparseSet { testDomain, 2u };
		const auto old = key(1uL, 7u);
		const auto next = key(2uL, 7u);
		{
			auto w = deferred.claim(0u);
			w.push(SetOp { old, 0u, true });
		}
		deferred.merge();
		ASSERT_TRUE(deferred.set().contains(old));

		{
			auto a = deferred.claim(0u);
			auto b = deferred.claim(1u);
			a.push(SetOp { next, 2u, true });
			b.push(SetOp { old, 1u, false });
		}
		deferred.merge();
		EXPECT_FALSE(deferred.set().contains(old));
		EXPECT_TRUE(deferred.set().contains(next));
		EXPECT_EQ(deferred.set().size(), 1u);
	}

	TEST(DeferredSparseSet, SameResultAnyShardCount) {
		auto ops = Vector<SetOp> {};
		auto rng = std::mt19937 { 1234u };
		for (u32 i = 0u; i < 10'000u; ++i) {
			// uid is a function of slot so no slot is ever held by two uids
			const auto slot = rng() % 300u;
			ops.push_back(SetOp { key(slot + 1uL, slot), i, (rng() % 3u) != 0u });
		}

		auto results = Vector<Vector<Handle>> {};
		for (const auto shards : { 1u, 2u, 5u, 8u }) {
			auto deferred = DeferredSparseSet { testDomain, static_cast<u16>(shards) };
			{
				auto fill = deferred.claim(0u);
				for (u32 slot = 0u; slot < 300u; slot += 2u) {
					fill.push(SetOp { key(slot + 1uL, slot), 0u, true });
				}
			}
			deferred.merge();
			ASSERT_EQ(deferred.set().size(), 150u);
			for (u32 s = 0u; s < shards; ++s) {
				auto w = deferred.claim(static_cast<u16>(s));
				for (u32 i = s; i < ops.size(); i += shards) {
					w.push(SetOp { ops[i] });
				}
			}
			deferred.merge();
			const auto dense = deferred.set().dense();
			results.emplace_back(dense.begin(), dense.end());
		}

		ASSERT_FALSE(results.front().empty());
		for (const auto& r : results) {
			EXPECT_EQ(r, results.front());
		}
	}

	TEST(DeferredSparseSetDeathTest, EqualOrderOppositeOps) {
		auto deferred = DeferredSparseSet { testDomain, 1u };
		{
			auto w = deferred.claim(0u);
			w.push(SetOp { key(1uL, 4u), 1u, true });
			w.push(SetOp { key(1uL, 4u), 1u, false });
		}
		EXPECT_DEATH(std::ignore = deferred.merge(), "");
	}

	TEST(DeferredSparseSetDeathTest, InsertAtSlotOfLiveOtherUid) {
		auto deferred = DeferredSparseSet { testDomain, 1u };
		{
			auto w = deferred.claim(0u);
			w.push(SetOp { key(1uL, 7u), 0u, true });
		}
		deferred.merge();
		{
			auto w = deferred.claim(0u);
			w.push(SetOp { key(2uL, 7u), 1u, true });
		}
#if defined(NDEBUG)
		// assertd is a no-op: the insert is dropped and the set stays unchanged.
		EXPECT_EQ(deferred.merge(), 0u);
		EXPECT_TRUE(deferred.set().contains(key(1uL, 7u)));
		EXPECT_FALSE(deferred.set().contains(key(2uL, 7u)));
#else
		EXPECT_DEATH(std::ignore = deferred.merge(), "");
#endif
	}

	TEST(DeferredSparseSet, StressParallelInserts) {
		constexpr auto threads = 8u;
		constexpr auto perThread = 64u;
		auto deferred = DeferredSparseSet { testDomain, threads };

		for (u32 round = 0u; round < 100u; ++round) {
			{
				auto workers = Vector<std::jthread> {};
				for (u32 t = 0u; t < threads; ++t) {
					workers.emplace_back(
						[&deferred, t, round] {
							auto w = deferred.claim(static_cast<u16>(t));
							for (u32 i = 0u; i < perThread; ++i) {
								const auto id = t * perThread + i;
								w.push(SetOp { key(round * 1000uL + id + 1uL, id), 0u, true });
							}
						}
					);
				}
			}
			EXPECT_EQ(deferred.merge(), threads * perThread);
			ASSERT_EQ(deferred.set().size(), threads * perThread);
			for (u32 id = 0u; id < threads * perThread; ++id) {
				ASSERT_TRUE(deferred.set().contains(key(round * 1000uL + id + 1uL, id)));
			}

			{
				auto w = deferred.claim(0u);
				for (u32 id = 0u; id < threads * perThread; ++id) {
					w.push(SetOp { key(round * 1000uL + id + 1uL, id), 1u, false });
				}
			}
			deferred.merge();
			ASSERT_EQ(deferred.set().size(), 0u);
		}
	}

	/**/

	namespace {
		[[nodiscard]] Handle key(const u64 uid_, const u32 slot_) {
			return Handle::make(Uid { uid_ }, Location::make(testDomain, SlotIndex { slot_ }));
		}
	}
}
