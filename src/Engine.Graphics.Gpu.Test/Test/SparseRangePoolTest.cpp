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

TEST_F(SparseRangePoolGpu, PooledClampsToDeviceLimits) {

	if (device()->maxBufferSize() > 4uLL * 1024uLL * 1024uLL * 1024uLL) {
		GTEST_SKIP() << "maxBufferSize above 4 GiB; a pool of that size may exceed the sparse address space";
	}

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(device()->maxBufferSize() + 64uLL * 1024uLL);

	const auto view = pool.acquire(256uLL);
	ASSERT_NE(view, nullptr);
	EXPECT_EQ(
		view->owner().size(),
		(std::min)(
			(std::min)(device()->maxBufferSize(), u64 { device()->limits().maxStorageBufferRange }),
			2uLL * 1024uLL * 1024uLL * 1024uLL
		)
	);

	device()->vkDevice().waitIdle();
	pool.destroy();
}

TEST_F(SparseRangePoolGpu, LegacyPoolClampsToStorageRange) {

	const auto features = device()->vkPhysicalDevice().getFeatures();
	if (not features.sparseBinding || not features.sparseResidencyBuffer) {
		GTEST_SKIP() << "device lacks sparseBinding/sparseResidencyBuffer; SparseRangePooled cannot create its buffer (W15.23)";
	}

	const auto maxBufferSize = device()->maxBufferSize();
	const auto maxStorageBufferRange = static_cast<u64>(device()->limits().maxStorageBufferRange);
	RecordProperty("maxBufferSize", std::to_string(maxBufferSize));
	RecordProperty("maxStorageBufferRange", std::to_string(maxStorageBufferRange));

	const auto check = [&](const ptr<const char> name_, const vk::BufferUsageFlags usage_, const u64 request_, const u64 elementSize_) {
		auto pool = SparseRangePooled<void> { device() };
		pool._vkBufferUsage = usage_ | vk::BufferUsageFlagBits::eTransferSrc | vk::BufferUsageFlagBits::eTransferDst;
		pool.setup(request_, elementSize_);

		const auto capacity = pool.tailSpace();
		const auto reservation = legacyPoolReservation(request_, maxBufferSize, maxStorageBufferRange, elementSize_);
		RecordProperty(std::string { name_ } + "Reservation", std::to_string(reservation));
		RecordProperty(std::string { name_ } + "Capacity", std::to_string(capacity));

		auto view = pool.acquire(elementSize_);
		ASSERT_NE(view, nullptr);
		const auto alignment = static_cast<u64>(view->owner().memory()->layout().align);
		EXPECT_EQ(view->owner().size(), reservation);
		EXPECT_EQ(capacity, reservation / alignment * alignment / elementSize_ * elementSize_);
		EXPECT_EQ(capacity % elementSize_, 0uLL);
		// pages are bound whole, so the page holding the last usable element has to end inside the buffer
		EXPECT_LE((capacity + alignment - 1uLL) / alignment * alignment, reservation);
		EXPECT_LE(capacity, maxStorageBufferRange);

		view.reset();
		device()->vkDevice().waitIdle();
		pool.destroy();
	};

	constexpr auto elements = 1024uLL * 1024uLL * 1024uLL;
	check("vertex", vk::BufferUsageFlagBits::eVertexBuffer, elements * 52uLL, 52uLL);
	check("index", vk::BufferUsageFlagBits::eIndexBuffer, elements * 4uLL, 4uLL);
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

TEST_F(SparseRangePoolGpu, PooledGrowthBindsOnlyNewPages) {

	constexpr auto capacity = 16uLL * 1024uLL * 1024uLL;

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(capacity);

	const auto first = pool.acquire(1uLL);
	ASSERT_NE(first, nullptr);
	const auto& buffer = first->owner();
	const auto pageSize = static_cast<u64>(buffer.memory()->layout().align);

	// Each range is one page long and starts inside the last bound page, so it adds exactly one page.
	for (auto page = 1uLL; page < 4uLL; ++page) {
		const auto view = pool.acquire(pageSize);
		ASSERT_NE(view, nullptr);

		ASSERT_EQ(buffer.bindings().size(), 1uLL);
		EXPECT_EQ(buffer.bindings()[0].resourceOffset, page * pageSize);
	}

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

TEST_F(SparseRangePoolGpu, PooledConcurrentGrowthAndReuse) {

	constexpr auto fibers = 4u;
	constexpr auto rounds = 24u;
	constexpr auto shortLived = 256uLL;
	constexpr auto capacity = 16uLL * 1024uLL * 1024uLL;

	auto pool = SparseRangePooled<void> { device() };
	pool._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst;
	pool.setup(capacity);

	const auto first = pool.acquire(1uLL);
	ASSERT_NE(first, nullptr);
	const auto halfPage = static_cast<u64>(first->owner().memory()->layout().align) / 2uLL;
	const auto space = pool.tailSpace();
	ASSERT_GE(space, fibers * (rounds * halfPage + shortLived));

	const auto isBacked = [](ref<const SparseBufferView> view_) {
		auto covered = view_.offset();
		for (const auto& page : view_.pages()) {
			if (not page->residential() || page->resourceOffset() > covered) {
				return false;
			}

			covered = (std::max)(covered, page->resourceOffset() + page->resourceSize());
		}
		return covered >= view_.offset() + view_.size();
	};

	auto lock = std::mutex {};
	auto views = std::vector<uptr<SparseBufferView>> {};
	auto broken = std::atomic<u32> { 0u };
	auto done = std::latch { fibers };

	for (auto f = 0u; f < fibers; ++f) {
		onFiber(
			[&] {
				for (auto i = 0u; i < rounds; ++i) {
					auto kept = pool.acquire(halfPage);
					auto reused = pool.acquire(shortLived);
					if (kept == nullptr || reused == nullptr || not isBacked(*kept) || not isBacked(*reused)) {
						++broken;
					}

					if (reused != nullptr) {
						pool.release(std::move(reused));
					}

					std::scoped_lock guard { lock };
					views.push_back(std::move(kept));
				}
				done.count_down();
			}
		);
	}

	done.wait();

	EXPECT_EQ(broken.load(), 0u);
	// At most one short-lived range per fiber came from the tail.
	EXPECT_GE(pool.tailSpace(), space - fibers * (rounds * halfPage + shortLived));

	views.clear();
	device()->vkDevice().waitIdle();
	pool.destroy();
}
