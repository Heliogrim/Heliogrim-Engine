#include "pch.h"

/**/

#include "RetireFrames.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;

namespace {
	[[nodiscard]] InstanceId dynamic(ref<BlockAllocator> allocator_);

	[[nodiscard]] GroupId group(ref<BlockAllocator> allocator_, ref<Vector<InstanceId>> ids_);

	[[nodiscard]] u32 slotsTaken(ref<const BlockAllocatorDesc> desc_, const u32 size_);
}

namespace hg::test {
	TEST(SceneBlockAllocator, GroupTakesSmallestClass) {
		EXPECT_EQ(slotsTaken({}, 20u), 32u);
		EXPECT_EQ(slotsTaken({}, 32u), 32u);
		EXPECT_EQ(slotsTaken({}, 33u), 64u);
		EXPECT_EQ(slotsTaken({}, 200u), 256u);
		EXPECT_EQ(slotsTaken({}, 600u), 640u);

		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(600uz);
		const auto centres = Vector<math::fvec3>(600uz);
		ASSERT_TRUE(allocator.allocateGroup(math::ivec3 { 1, 2, 3 }, true, centres, ids).has_value());

		const auto last = allocator.blockOf(ids[599]);
		ASSERT_TRUE(last.has_value());
		EXPECT_EQ(last->block, 2u);
		EXPECT_EQ(last->first, 512u);
		EXPECT_EQ(last->count, 88u);
		EXPECT_EQ(last->cell, (math::ivec3 { 1, 2, 3 }));
		EXPECT_TRUE(last->isStatic);
		EXPECT_EQ(allocator.stats().blockCount, 3u);
		EXPECT_EQ(allocator.stats().instanceCount, 600u);
		EXPECT_EQ(allocator.stats().instanceHighWater, 600u);
	}

	TEST(SceneBlockAllocator, GroupFillsSlotsInMortonOrder) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u } } };
		auto centres = Vector<math::fvec3> {};
		for (auto i = 0u; i < 40u; ++i) {
			// 17 is coprime to 40: every x once, scattered.
			centres.emplace_back( static_cast<f32>((i * 17u) % 40u), 0.F, 0.F );
		}

		auto ids = Vector<InstanceId>(40uz);
		ASSERT_TRUE(allocator.allocateGroup({}, true, centres, ids).has_value());

		const auto order = mortonOrder(centres);
		ASSERT_EQ(order.size(), 40uz);
		EXPECT_EQ(order[1], 33u);
		for (auto slot = 0u; slot < 40u; ++slot) {
			EXPECT_EQ(ids[order[slot]].index, slot);
		}
	}

	TEST(SceneBlockAllocator, HonoursClassSet) {
		const auto desc = BlockAllocatorDesc { .blockClasses = { 64u } };
		EXPECT_EQ(slotsTaken(desc, 1u), 64u);
		EXPECT_EQ(slotsTaken(desc, 65u), 128u);
	}

	TEST(SceneBlockAllocator, ReusesLowestBlockFirst) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u } } };
		auto ids = Vector<InstanceId>(1uz);
		const auto a = group(allocator, ids);
		const auto b = group(allocator, ids);
		static_cast<void>(group(allocator, ids));

		allocator.freeGroup(b);
		allocator.freeGroup(a);
		frames(*queue);

		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 0u);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 32u);
	}

	TEST(SceneBlockAllocator, ReusesLowestSlotFirst) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId> {};
		for (auto i = 0u; i < 5u; ++i) {
			ids.push_back(dynamic(allocator));
		}

		allocator.free(ids[3]);
		allocator.free(ids[1]);
		frames(*queue);

		EXPECT_EQ(dynamic(allocator).index, 1u);
		EXPECT_EQ(dynamic(allocator).index, 3u);
		EXPECT_EQ(dynamic(allocator).index, 5u);
	}

	TEST(SceneBlockAllocator, HoldsFreedIdsUntilTheTagCompletes) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };

		allocator.free(dynamic(allocator));
		queue->extract([] { return 1uLL; }, 0uLL);
		EXPECT_NE(dynamic(allocator).index, 0u);

		frames(*queue);
		EXPECT_EQ(dynamic(allocator).index, 0u);
	}

	TEST(SceneBlockAllocator, HoldsAFreedGroupUntilTheTagCompletes) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(1u);

		allocator.freeGroup(group(allocator, ids));
		queue->extract([] { return 1uLL; }, 0uLL);
		static_cast<void>(group(allocator, ids));
		EXPECT_NE(ids[0].index, 0u);

		frames(*queue);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 0u);
	}

	TEST(SceneBlockAllocator, GroupFreeDefersOneItem) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(600uz);
		const auto id = group(allocator, ids);

		const auto before = queue->deferred();
		allocator.freeGroup(id);
		EXPECT_EQ(queue->deferred(), before + 1uLL);
		EXPECT_EQ(allocator.stats().instanceCount, 0u);
		EXPECT_EQ(allocator.stats().blockCount, 0u);
		queue->drain();
	}

	TEST(SceneBlockAllocator, ItemOutlivesAllocator) {
		auto queue = make_smr<RetireQueue>();

		{
			auto allocator = BlockAllocator { queue, {} };
			auto ids = Vector<InstanceId>(3uz);
			allocator.freeGroup(group(allocator, ids));
			allocator.free(dynamic(allocator));
		}

		queue->drain();
		EXPECT_EQ(queue->ran(), queue->deferred());
	}

	TEST(SceneBlockAllocator, BumpsGenerationOnReuse) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		const auto first = dynamic(allocator);
		allocator.free(first);
		frames(*queue);

		const auto second = dynamic(allocator);
		EXPECT_EQ(second.index, first.index);
		EXPECT_NE(second.generation, first.generation);
	}

	TEST(SceneBlockAllocatorDeathTest, FreeOfStaleIdAsserts) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		const auto stale = dynamic(allocator);
		allocator.free(stale);
		frames(*queue);
		static_cast<void>(dynamic(allocator));

		auto ids = Vector<InstanceId>(8uz);
		const auto freed = group(allocator, ids);
		allocator.freeGroup(freed);

		EXPECT_FALSE(allocator.blockOf(InstanceId { 0xFFFFFFFFu }).has_value());
#if defined(NDEBUG)
		// assertd is a no-op: the free is dropped and the new owner of the slot stays live.
		allocator.freeGroup(freed);
		allocator.markEscaped(stale);
		allocator.free(stale);
		EXPECT_EQ(allocator.stats().instanceCount, 1u);
#else
		EXPECT_DEATH(allocator.free(stale), "");
		EXPECT_DEATH(allocator.freeGroup(freed), "");
		EXPECT_DEATH(allocator.markEscaped(stale), "");
#endif
	}

	TEST(SceneBlockAllocator, LogsAndFailsAtMaximum) {
		Logger::setup();

		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u }, .maxInstances = 64u } };
		auto ids = Vector<InstanceId>(65uz);
		const auto centres = Vector<math::fvec3>(65uz);
		EXPECT_FALSE(allocator.allocateGroup({}, true, centres, ids).has_value());
		EXPECT_EQ(allocator.stats().blockHighWater, 0u);
		EXPECT_EQ(allocator.stats().instanceCount, 0u);

		for (auto i = 0u; i < 64u; ++i) {
			ids[i] = dynamic(allocator);
		}
		EXPECT_FALSE(allocator.allocateDynamic().has_value());

		allocator.free(ids[7]);
		frames(*queue);
		EXPECT_EQ(dynamic(allocator).index, 7u);

		Logger::destroy();
	}

	TEST(SceneBlockAllocator, EscapedInstanceKeepsItsBlock) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u } } };
		auto ids = Vector<InstanceId>(2uz);
		const auto id = group(allocator, ids);
		const auto escaped = ids[1];

		allocator.markEscaped(escaped);
		allocator.freeGroup(id);
		frames(*queue);

		EXPECT_EQ(allocator.stats().blockCount, 1u);
		EXPECT_EQ(allocator.stats().instanceCount, 1u);
		EXPECT_EQ(allocator.blockOf(escaped)->count, 2u);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 32u);

		allocator.free(escaped);
		EXPECT_EQ(allocator.blockOf(escaped)->count, 0u);
		frames(*queue);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 0u);
	}

	TEST(SceneBlockAllocator, FreedGroupMemberLeavesDeadSlot) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u } } };
		auto ids = Vector<InstanceId>(2uz);
		const auto id = group(allocator, ids);

		allocator.free(ids[0]);
		frames(*queue);
		EXPECT_EQ(allocator.blockOf(ids[1])->count, 2u);
		EXPECT_EQ(dynamic(allocator).index, 32u);

		allocator.freeGroup(id);
		frames(*queue);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 0u);
	}

	TEST(SceneBlockAllocator, HighWaterMarkNeverFalls) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(40uz);
		allocator.freeGroup(group(allocator, ids));
		frames(*queue);

		EXPECT_EQ(allocator.stats().instanceCount, 0u);
		EXPECT_EQ(allocator.stats().instanceHighWater, 40u);
		EXPECT_EQ(allocator.stats().blockHighWater, 1u);
		static_cast<void>(dynamic(allocator));
		EXPECT_EQ(allocator.stats().instanceHighWater, 65u);
	}

	TEST(SceneBlockAllocator, DynamicReuseClearsOwnerData) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(200uz);
		const auto centres = Vector<math::fvec3>(200uz);
		const auto first = allocator.allocateGroup(math::ivec3 { 1, 2, 3 }, true, centres, ids);
		ASSERT_TRUE(first.has_value());
		allocator.freeGroup(*first);
		frames(*queue);

		const auto reused = allocator.blockOf(dynamic(allocator));
		ASSERT_TRUE(reused.has_value());
		EXPECT_EQ(reused->block, 0u);
		EXPECT_FALSE(reused->isStatic);
		EXPECT_EQ(reused->cell, (math::ivec3 { 0, 0, 0 }));
		EXPECT_EQ(reused->count, 1u);
	}

	TEST(SceneBlockAllocator, GroupReuseTakesNewOwnerData) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, {} };
		auto ids = Vector<InstanceId>(2uz);
		const auto centres = Vector<math::fvec3>(2uz);
		const auto first = allocator.allocateGroup(math::ivec3 { 1, 2, 3 }, true, centres, ids);
		ASSERT_TRUE(first.has_value());
		allocator.freeGroup(*first);
		frames(*queue);

		ASSERT_TRUE(allocator.allocateGroup(math::ivec3 { 4, 5, 6 }, false, centres, ids).has_value());
		const auto reused = allocator.blockOf(ids[0]);
		ASSERT_TRUE(reused.has_value());
		EXPECT_EQ(reused->block, 0u);
		EXPECT_FALSE(reused->isStatic);
		EXPECT_EQ(reused->cell, (math::ivec3 { 4, 5, 6 }));
	}

	TEST(SceneBlockAllocator, EscapedMembersReleaseBlockOnce) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u } } };
		auto ids = Vector<InstanceId>(3uz);
		const auto id = group(allocator, ids);
		const auto a = ids[1];
		const auto b = ids[2];

		allocator.markEscaped(a);
		allocator.markEscaped(b);
		allocator.freeGroup(id);
		allocator.free(a);
		frames(*queue);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 32u);

		allocator.free(b);
		frames(*queue);
		EXPECT_EQ(allocator.stats().blockCount, 1u);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 0u);
		static_cast<void>(group(allocator, ids));
		EXPECT_EQ(ids[0].index, 64u);
	}

	TEST(SceneBlockAllocator, ConcurrentAllocateAndFree) {
		constexpr auto threadCount = 4u;
		constexpr auto rounds = 200u;

		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, { .blockClasses = { 32u, 64u } } };

		auto mtx = std::mutex {};
		auto live = std::set<u32> {};
		auto failures = std::atomic<u32> { 0u };
		auto running = std::atomic<u32> { threadCount };

		const auto claim = [&](const InstanceId id_) {
			const auto lock = std::scoped_lock<std::mutex> { mtx };
			if (not live.insert(id_.index).second) {
				++failures;
			}
		};
		const auto unclaim = [&](const InstanceId id_) {
			const auto lock = std::scoped_lock<std::mutex> { mtx };
			live.erase(id_.index);
		};

		{
			auto threads = Vector<std::jthread> {};
			for (auto t = 0u; t < threadCount; ++t) {
				threads.emplace_back(
					[&]() {
						auto ids = Vector<InstanceId>(40uz);
						const auto centres = Vector<math::fvec3>(40uz);
						for (auto i = 0u; i < rounds; ++i) {
							const auto single = allocator.allocateDynamic();
							const auto id = allocator.allocateGroup({}, true, centres, ids);
							if (not single.has_value() || not id.has_value()) {
								++failures;
								break;
							}

							claim(*single);
							std::ranges::for_each(ids, claim);

							unclaim(*single);
							allocator.free(*single);
							std::ranges::for_each(ids, unclaim);
							allocator.freeGroup(*id);
						}
						--running;
					}
				);
			}

			while (running.load() != 0u) {
				frames(*queue, 1u);
				std::this_thread::yield();
			}
		}

		queue->drain();
		EXPECT_EQ(failures.load(), 0u);
		EXPECT_EQ(allocator.stats().instanceCount, 0u);
	}
}

/**/

namespace {
	InstanceId dynamic(ref<BlockAllocator> allocator_) {
		const auto id = allocator_.allocateDynamic();
		EXPECT_TRUE(id.has_value());
		return id.value_or(InstanceId {});
	}

	GroupId group(ref<BlockAllocator> allocator_, ref<Vector<InstanceId>> ids_) {
		const auto centres = Vector<math::fvec3>(ids_.size());
		const auto id = allocator_.allocateGroup({}, true, centres, ids_);
		EXPECT_TRUE(id.has_value());
		return id.value_or(GroupId {});
	}

	u32 slotsTaken(ref<const BlockAllocatorDesc> desc_, const u32 size_) {
		auto queue = make_smr<RetireQueue>();
		auto allocator = BlockAllocator { queue, desc_ };
		auto ids = Vector<InstanceId>(size_);
		static_cast<void>(group(allocator, ids));
		auto next = Vector<InstanceId>(1uz);
		static_cast<void>(group(allocator, next));
		return next[0].index;
	}
}
