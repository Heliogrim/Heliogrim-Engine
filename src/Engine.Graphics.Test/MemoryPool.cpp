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
	TEST(MemoryPoolTest, MetricsCoverOnlyHeldMemory) {
		constexpr auto page = 65536uLL;
		const auto native = make_sptr<FakeNativeAllocator>();
		const auto layout = MemoryLayout { page, MemoryProperties { MemoryProperty::eDeviceLocal }, 0x1u };
		auto pool = MemoryPool { layout };

		const auto take = [&](const u64 blockSize_, ref<uptr<AllocatedMemory>> dst_) {
			if (blockSize_ > 0uLL) {
				auto block = uptr<AllocatedMemory> {};
				ASSERT_EQ(native->allocate(layout, blockSize_, block), AllocationResult::eSuccess);
				pool.push(std::move(block));
			}
			ASSERT_EQ(pool.allocate(page, dst_), AllocationResult::eSuccess);
		};
		const auto expectPages = [&](const u64 total_, const u64 used_) {
			EXPECT_EQ(pool.totalMemory(), total_ * page);
			EXPECT_EQ(pool.usedMemory(), used_ * page);
			EXPECT_EQ(pool.allocCount(), used_);
		};

		auto parts = std::array<uptr<AllocatedMemory>, 4> {};
		for (auto i = 0uz; i < parts.size(); ++i) {
			take(i == 0uz ? 4uLL * page : 0uLL, parts[i]);
		}
		auto whole = std::array<uptr<AllocatedMemory>, 2> {};
		for (auto& mem : whole) {
			take(page, mem);
		}
		expectPages(6uLL, 6uLL);

		EXPECT_FALSE(pool.free(whole[0]));
		native->free(std::move(whole[0]));
		expectPages(5uLL, 5uLL);

		for (auto i = 0uz; i < parts.size(); ++i) {
			EXPECT_TRUE(pool.free(parts[i]));
			const auto left = parts.size() - i - 1uz;
			expectPages(left > 0uz ? 5uLL : 1uLL, 1uLL + left);
		}
		EXPECT_EQ(native->_live.load(), 1);

		EXPECT_FALSE(pool.free(whole[1]));
		native->free(std::move(whole[1]));
		expectPages(0uLL, 0uLL);
		EXPECT_EQ(native->_live.load(), 0);

		auto unused = uptr<AllocatedMemory> {};
		ASSERT_EQ(native->allocate(layout, page, unused), AllocationResult::eSuccess);
		pool.push(std::move(unused));
		pool.tidy();
		expectPages(0uLL, 0uLL);
		EXPECT_EQ(native->_live.load(), 0);
	}

	TEST(MemoryPoolTest, PartsFreedAfterTidyLeaveNoUsedMemory) {
		constexpr auto page = 65536uLL;
		const auto native = make_sptr<FakeNativeAllocator>();
		const auto layout = MemoryLayout { page, MemoryProperties { MemoryProperty::eDeviceLocal }, 0x1u };
		auto pool = MemoryPool { layout };

		auto block = uptr<AllocatedMemory> {};
		ASSERT_EQ(native->allocate(layout, 2uLL * page, block), AllocationResult::eSuccess);
		pool.push(std::move(block));

		auto parts = std::array<uptr<AllocatedMemory>, 2> {};
		for (auto& mem : parts) {
			ASSERT_EQ(pool.allocate(page, mem), AllocationResult::eSuccess);
		}

		pool.tidy();
		EXPECT_EQ(pool.totalMemory(), 0uLL);
		EXPECT_EQ(native->_live.load(), 0);

		for (auto& mem : parts) {
			EXPECT_FALSE(pool.free(mem));
			mem->allocator = nullptr;
			mem->parent = nullptr;
			mem->vkMemory = nullptr;
		}
		EXPECT_EQ(pool.usedMemory(), 0uLL);
		EXPECT_EQ(pool.allocCount(), 0u);
	}
}
