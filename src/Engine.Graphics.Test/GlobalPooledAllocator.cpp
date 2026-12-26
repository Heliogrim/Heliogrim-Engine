#include "pch.h"

/**/

#include "FakeNativeAllocator.hpp"

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::memory;

namespace hg::test {
	TEST(GlobalPooledAllocatorTest, ConcurrentPooledAllocateAndFree) {
		const auto native = make_sptr<FakeNativeAllocator>();
		{
			GlobalPooledAllocator alloc { native };
			const MemoryLayout layout { 65536uLL, MemoryProperties { MemoryProperty::eDeviceLocal }, 0x1u };

			constexpr auto threads = 8uz;
			constexpr auto rounds = 500uz;
			std::atomic<u64> failures { 0uLL };
			{
				Vector<std::jthread> workers {};
				for (auto t = 0uz; t < threads; ++t) {
					workers.emplace_back(
						[&] {
							Vector<uptr<AllocatedMemory>> held {};
							for (auto r = 0uz; r < rounds; ++r) {
								uptr<AllocatedMemory> mem {};
								if (alloc.allocate(layout, 65536uLL, mem) != AllocationResult::eSuccess || mem == nullptr) {
									failures.fetch_add(1uLL, std::memory_order_relaxed);
									continue;
								}
								held.emplace_back(std::move(mem));
								// Free in bursts, so pool splits and merges interleave across threads.
								if (held.size() >= 4uz) {
									for (auto& entry : held) {
										AllocatedMemory::free(std::move(entry));
									}
									held.clear();
								}
							}
							for (auto& entry : held) {
								AllocatedMemory::free(std::move(entry));
							}
						}
					);
				}
			}

			EXPECT_EQ(failures.load(), 0uLL);
		}
		EXPECT_EQ(native->_live.load(), 0);
	}

	TEST(GlobalPooledAllocatorTest, FailedNativeAllocationIsReported) {
		const auto native = make_sptr<FakeNativeAllocator>();
		auto alloc = GlobalPooledAllocator { native };
		const auto layout = MemoryLayout { 65536uLL, MemoryProperties { MemoryProperty::eDeviceLocal }, 0x1u };

		native->_budget = 0;
		auto mem = uptr<AllocatedMemory> {};
		EXPECT_EQ(alloc.allocate(layout, 65536uLL, mem), AllocationResult::eOutOfMemory);
		EXPECT_EQ(mem, nullptr);

		native->_budget = 1;
		ASSERT_EQ(alloc.allocate(layout, 65536uLL, mem), AllocationResult::eSuccess);
		ASSERT_NE(mem, nullptr);
		AllocatedMemory::free(std::move(mem));
	}

	TEST(GlobalPooledAllocatorTest, GrowthFallsBackToSmallerAlignedBlocks) {
		constexpr auto page = 65536uLL;
		const auto native = make_sptr<FakeNativeAllocator>();
		{
			auto alloc = GlobalPooledAllocator { native };
			const auto layout = MemoryLayout { page, MemoryProperties { MemoryProperty::eDeviceLocal }, 0x1u };

			constexpr auto limits = std::array<u64, 7> { 1uLL, 1uLL, 1uLL, 8uLL, 8uLL, 2uLL, 2uLL };
			auto pages = std::array<uptr<AllocatedMemory>, 7> {};
			for (auto i = 0uz; i < pages.size(); ++i) {
				native->_maxSize = limits[i] * page;
				ASSERT_EQ(alloc.allocate(layout, page, pages[i]), AllocationResult::eSuccess);
				ASSERT_NE(pages[i], nullptr);
				EXPECT_EQ(pages[i]->offset % page, 0uLL);
				EXPECT_EQ(pages[i]->size, page);
			}

			// Three single pages, then two blocks of two pages.
			EXPECT_EQ(native->_live.load(), 5);

			for (auto& mem : pages) {
				AllocatedMemory::free(std::move(mem));
			}
		}
		EXPECT_EQ(native->_live.load(), 0);
	}
}
