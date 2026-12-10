#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	class SparseRangePoolGpu :
		public ExecutorGpu {};
}

TEST_F(SparseRangePoolGpu, PooledClampsToMaxBufferSize) {

	if (device()->maxBufferSize() > 4uLL * 1024uLL * 1024uLL * 1024uLL) {
		GTEST_SKIP() << "maxBufferSize above 4 GiB; a pool of that size may exceed the sparse address space";
	}

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(device()->maxBufferSize() + 64uLL * 1024uLL);

	const auto view = pool.acquire(256uLL);
	ASSERT_NE(view, nullptr);
	EXPECT_EQ(view->owner().size(), device()->maxBufferSize());

	device()->vkDevice().waitIdle();
	pool.destroy();
}

TEST_F(SparseRangePoolGpu, PooledReportsExhaustion) {

	constexpr auto capacity = 256uLL * 1024uLL;

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(capacity);

	auto first = pool.acquire(capacity / 2uLL);
	auto second = pool.acquire(capacity / 2uLL);
	ASSERT_NE(first, nullptr);
	ASSERT_NE(second, nullptr);
	EXPECT_EQ(pool.tailSpace(), 0uLL);

	EXPECT_EQ(pool.acquire(1uLL), nullptr);
	EXPECT_EQ(pool.tailSpace(), 0uLL);

	device()->vkDevice().waitIdle();
	pool.destroy();
}

TEST_F(SparseRangePoolGpu, PooledConcurrentAcquireAtTail) {

	constexpr auto fibers = 4u;
	constexpr auto chunk = 4096uLL;
	constexpr auto capacity = 256uLL * 1024uLL;

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(capacity);

	std::mutex lock;
	std::vector<uptr<SparseBufferView>> views {};
	std::latch done { fibers };

	for (auto f = 0u; f < fibers; ++f) {
		onFiber(
			[&] {
				// Every fiber asks for more than its share, so the tail is hit concurrently.
				for (auto i = 0u; i < capacity / chunk; ++i) {
					auto view = pool.acquire(chunk);
					if (view == nullptr) {
						continue;
					}

					std::scoped_lock guard { lock };
					views.push_back(std::move(view));
				}
				done.count_down();
			}
		);
	}

	done.wait();

	EXPECT_EQ(views.size(), capacity / chunk);
	EXPECT_EQ(pool.tailSpace(), 0uLL);

	std::ranges::sort(views, {}, [](const auto& view_) { return view_->offset(); });
	auto end = 0uLL;
	for (const auto& view : views) {
		EXPECT_GE(view->offset(), end);
		end = view->offset() + view->size();
		EXPECT_LE(end, capacity);
	}

	views.clear();
	device()->vkDevice().waitIdle();
	pool.destroy();
}
