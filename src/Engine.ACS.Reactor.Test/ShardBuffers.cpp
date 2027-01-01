#include "pch.h"

/**/

#include <stdexcept>

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		struct Record {
			u32 shard;
			u32 round;
			u32 index;
		};
	}

	TEST(ShardBuffers, DrainInShardOrder) {
		auto buffers = ShardBuffers<u32> { 3u };
		EXPECT_EQ(buffers.shards(), 3u);

		{
			auto w0 = buffers.claim(0u);
			w0.push(1u);
			w0.push(2u);
			auto w2 = buffers.claim(2u);
			w2.push(3u);
		}

		auto seen = Vector<Vector<u32>> {};
		buffers.drain(
			[&](const std::span<const std::span<u32>> shards_) {
				for (const auto& items : shards_) {
					seen.emplace_back(items.begin(), items.end());
				}
			}
		);
		ASSERT_EQ(seen.size(), 3uz);
		EXPECT_EQ(seen[0], (Vector<u32> { 1u, 2u }));
		EXPECT_TRUE(seen[1].empty());
		EXPECT_EQ(seen[2], (Vector<u32> { 3u }));

		auto total = 0uz;
		auto count = 0uz;
		buffers.drain(
			[&](const std::span<const std::span<u32>> shards_) {
				count = shards_.size();
				for (const auto& items : shards_) {
					total += items.size();
				}
			}
		);
		EXPECT_EQ(count, 3uz);
		EXPECT_EQ(total, 0uz);
	}

	TEST(ShardBuffers, WriterReleaseOnDestroy) {
		auto buffers = ShardBuffers<u32> { 1u };
		{
			auto writer = buffers.claim(0u);
			writer.push(7u);
		}
		buffers.drain([](std::span<const std::span<u32>>) {});

		auto again = buffers.claim(0u);
		again.push(8u);
	}

	TEST(ShardBuffers, StressClaimPushDrain) {
		constexpr auto shardCount = 8u;
		constexpr auto rounds = 200u;
		constexpr auto perRound = 5'000u;

		auto buffers = ShardBuffers<Record> { shardCount };

		// Round join: every shard and main arrive at `joined`; `go` releases the next round.
		auto go = std::barrier<> { shardCount + 1u };
		auto joined = std::barrier<> { shardCount + 1u };

		auto threads = Vector<std::jthread> {};
		for (auto shard = 0u; shard < shardCount; ++shard) {
			threads.emplace_back(
				[&, shard] {
					for (auto round = 0u; round < rounds; ++round) {
						go.arrive_and_wait();
						{
							auto writer = buffers.claim(static_cast<u16>(shard));
							for (auto i = 0u; i < perRound; ++i) {
								writer.push(Record { shard, round, i });
							}
						}
						joined.arrive_and_wait();
					}
				}
			);
		}

		for (auto round = 0u; round < rounds; ++round) {
			go.arrive_and_wait();
			joined.arrive_and_wait();

			auto count = 0uz;
			auto ordered = true;
			buffers.drain(
				[&](const std::span<const std::span<Record>> shards_) {
					for (auto shard = 0uz; shard < shards_.size(); ++shard) {
						auto expected = 0u;
						for (const auto& rec : shards_[shard]) {
							ordered = ordered && rec.shard == shard && rec.round == round && rec.index == expected;
							++expected;
							++count;
						}
					}
				}
			);
			EXPECT_EQ(count, static_cast<size_t>(shardCount) * perRound);
			EXPECT_TRUE(ordered);
		}
	}

	TEST(ShardBuffers, ThrowingDrainLeavesBuffersUsable) {
		auto buffers = ShardBuffers<u32> { 2u };
		{
			auto writer = buffers.claim(0u);
			writer.push(1u);
		}
		EXPECT_THROW(
			buffers.drain([](std::span<const std::span<u32>>) { throw std::runtime_error { "fn" }; }),
			std::runtime_error
		);

		{
			auto writer = buffers.claim(0u);
			writer.push(2u);
		}
		auto seen = Vector<u32> {};
		buffers.drain(
			[&](const std::span<const std::span<u32>> shards_) {
				for (const auto& items : shards_) {
					seen.insert(seen.end(), items.begin(), items.end());
				}
			}
		);
		EXPECT_EQ(seen, (Vector<u32> { 2u }));

		auto stale = 0uz;
		buffers.drain(
			[&](const std::span<const std::span<u32>> shards_) {
				for (const auto& items : shards_) {
					stale += items.size();
				}
			}
		);
		EXPECT_EQ(stale, 0uz);
	}

	TEST(ShardBuffers, DrainWithLiveWriterAsserts) {
		auto buffers = ShardBuffers<u32> { 2u };
		auto writer = buffers.claim(0u);
		EXPECT_DEATH(buffers.drain([](std::span<const std::span<u32>>) {}), "");
	}

	TEST(ShardBuffers, SecondClaimOfLiveShardAsserts) {
		auto buffers = ShardBuffers<u32> { 2u };
		auto writer = buffers.claim(1u);
		EXPECT_DEATH(std::ignore = buffers.claim(1u), "");
	}

	TEST(ShardBuffers, ClaimOutOfRangeAsserts) {
		auto buffers = ShardBuffers<u32> { 2u };
		EXPECT_DEATH(std::ignore = buffers.claim(buffers.shards()), "");
	}

	TEST(ShardBuffers, ClaimDuringDrainAsserts) {
		auto buffers = ShardBuffers<u32> { 2u };
		EXPECT_DEATH(
			buffers.drain([&](std::span<const std::span<u32>>) { std::ignore = buffers.claim(0u); }),
			""
		);
	}
}
