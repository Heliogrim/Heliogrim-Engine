#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	class SparseInstancePoolGpu :
		public GpuTest {};

	class SparseInstancePoolDeathTest :
		public GpuTest {};

	inline constexpr u32 pattern = 0xA5A5C0DEuL;

	void fillView(ref<const sptr<Device>> device_, ref<SparseInstancePooled<math::mat4>> pool_, ref<const SparseBufferView> view_);
}

TEST_F(SparseInstancePoolDeathTest, WriteOutOfRangePanics) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	EXPECT_DEATH(pool.write(1024uL, math::mat4 { 1.F }), "");

	pool.destroy();
}

TEST_F(SparseInstancePoolDeathTest, ReleaseOutOfRangePanics) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	EXPECT_DEATH(pool.release(1024uL), "");

	pool.destroy();
}

// The held bits exist in debug builds only.
#if defined(_DEBUG) && not defined(NDEBUG)
TEST_F(SparseInstancePoolDeathTest, DoubleReleasePanics) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	const auto slot = pool.acquire().instanceIndex;
	pool.release(slot);

	EXPECT_DEATH(pool.release(slot), "");

	pool.destroy();
}

TEST_F(SparseInstancePoolDeathTest, DoubleAcquirePanics) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	const auto slot = pool.acquire().instanceIndex;

	EXPECT_DEATH((void)pool.acquire(slot), "");

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, ReleaseWorksForSlotsBeforeAndAfterGrow) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(1uL);

	auto last = 0uL;
	for (auto i = 0uL; i < 70uL; ++i) {
		last = pool.acquire().instanceIndex;
	}

	pool.release(0uL);
	pool.release(last);

	pool.destroy();
}
#endif

TEST_F(SparseInstancePoolGpu, ReleaseAfterReacquireOfTheSameIndexWorks) {
	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	const auto slot = pool.acquire().instanceIndex;
	pool.release(slot);
	ASSERT_EQ(pool.acquire().instanceIndex, slot);
	pool.release(slot);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, WriteMarksOneRangeAndTakeClears) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	Pool pool { device() };
	pool.setup(8uL);

	const auto value = math::mat4 { 3.F };
	pool.write(3uL, value);

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions.front().dstOffset, 3uLL * stride);
	EXPECT_EQ(taken.regions.front().size, stride);
	ASSERT_EQ(taken.bytes.size(), stride);
	EXPECT_EQ(std::memcmp(taken.bytes.data(), &value, stride), 0);

	EXPECT_TRUE(pool.takeUploads().regions.empty());

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, LiveCountIsGrowOnlyHighWaterMark) {

	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);

	EXPECT_EQ(pool.takeUploads().liveCount, 0uL);

	std::ignore = pool.acquire(4uL);
	pool.write(4uL, math::mat4 { 1.F });
	pool.write(1uL, math::mat4 { 2.F });

	auto taken = pool.takeUploads();
	EXPECT_EQ(taken.liveCount, 5uL);

	pool.requeue(std::move(taken));
	EXPECT_EQ(pool.takeUploads().liveCount, 5uL);

	pool.release(4uL);
	EXPECT_EQ(pool.takeUploads().liveCount, 5uL);

	pool.destroy();
	pool.setup(8uL);
	EXPECT_EQ(pool.takeUploads().liveCount, 0uL);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, ReleaseZeroesSlotOnNextTake) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	std::ignore = pool.acquire(2uL);
	pool.write(2uL, math::mat4 { 3.F });
	const auto first = pool.takeUploads();
	ASSERT_EQ(first.regions.size(), 1uLL);

	pool.release(2uL);
	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions[0].dstOffset, 2uLL * stride);
	ASSERT_EQ(taken.regions[0].size, stride);
	EXPECT_EQ(taken.bytes, Vector<_::byte>(stride));
	EXPECT_EQ(taken.liveCount, first.liveCount);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, ReleaseAfterDestroyIsIgnored) {

	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(8uL);
	EXPECT_EQ(pool.acquire().instanceIndex, 0uL);

	pool.destroy();
	pool.release(0uL);

	pool.setup(8uL);
	EXPECT_EQ(pool.acquire().instanceIndex, 0uL);
	EXPECT_EQ(pool.acquire().instanceIndex, 1uL);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, AdjacentWritesMerge) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	pool.write(5uL, math::mat4 { 1.F });
	pool.write(4uL, math::mat4 { 2.F });

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions.front().dstOffset, 4uLL * stride);
	EXPECT_EQ(taken.regions.front().size, 2uLL * stride);
	EXPECT_EQ(taken.bytes.size(), 2uLL * stride);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, RewriteBeforeTakeKeepsLastValue) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	const auto last = math::mat4 { 7.F };
	pool.write(2uL, math::mat4 { 1.F });
	pool.write(2uL, last);

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	ASSERT_EQ(taken.bytes.size(), stride);
	EXPECT_EQ(std::memcmp(taken.bytes.data(), &last, stride), 0);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, RequeueReturnsRangesWithNewestBytes) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	pool.write(1uL, math::mat4 { 1.F });
	auto taken = pool.takeUploads();

	const auto newest = math::mat4 { 9.F };
	pool.write(1uL, newest);
	pool.requeue(std::move(taken));

	const auto again = pool.takeUploads();
	ASSERT_EQ(again.regions.size(), 1uLL);
	EXPECT_EQ(again.regions.front().dstOffset, stride);
	ASSERT_EQ(again.bytes.size(), stride);
	EXPECT_EQ(std::memcmp(again.bytes.data(), &newest, stride), 0);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, ShuffledWritesOverAllInstancesGiveOneRegion) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;
	constexpr auto count = 8uL;

	auto pool = Pool { device() };
	pool.setup(count);

	for (const auto instance : { 5uL, 0uL, 7uL, 2uL, 6uL, 1uL, 4uL, 3uL }) {
		pool.write(instance, math::mat4 { 1.F });
	}

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions.front().dstOffset, 0uLL);
	EXPECT_EQ(taken.regions.front().size, count * stride);
	EXPECT_EQ(taken.bytes.size(), count * stride);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, GappedWritesGiveOneRegionPerRun) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	for (const auto instance : { 7uL, 2uL, 1uL, 3uL }) {
		pool.write(instance, math::mat4 { 1.F });
	}

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 2uLL);
	EXPECT_EQ(taken.regions[0].dstOffset, 1uLL * stride);
	EXPECT_EQ(taken.regions[0].size, 3uLL * stride);
	EXPECT_EQ(taken.regions[1].dstOffset, 7uLL * stride);
	EXPECT_EQ(taken.regions[1].size, stride);
	EXPECT_EQ(taken.bytes.size(), 4uLL * stride);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, RequeuedBatchMergesWithNewerWrite) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	auto pool = Pool { device() };
	pool.setup(8uL);

	pool.write(1uL, math::mat4 { 1.F });
	pool.write(2uL, math::mat4 { 1.F });
	auto taken = pool.takeUploads();

	const auto newer = math::mat4 { 9.F };
	pool.write(3uL, newer);
	pool.requeue(std::move(taken));

	const auto again = pool.takeUploads();
	ASSERT_EQ(again.regions.size(), 1uLL);
	EXPECT_EQ(again.regions.front().dstOffset, 1uLL * stride);
	EXPECT_EQ(again.regions.front().size, 3uLL * stride);
	ASSERT_EQ(again.bytes.size(), 3uLL * stride);
	EXPECT_EQ(std::memcmp(again.bytes.data() + 2uLL * stride, &newer, stride), 0);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, GrowDefersOldBufferAndMarksLiveRangeDirty) {

	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(1uL);
	std::ignore = pool.takeUploads();

	const auto retire = device()->graphicsQueue()->retire();
	const auto deferred = retire->deferred();
	const auto ran = retire->ran();

	const auto n = static_cast<u32>(pool.getPoolView()->memorySize() / Pool::stride) + 1uL;
	const auto oldBuffer = pool.getPoolView()->vkBuffer();
	std::ignore = pool.acquire(n);
	EXPECT_NE(pool.getPoolView()->vkBuffer(), oldBuffer);

	// The old buffer is parked, not destroyed, while a frame could still read it.
	EXPECT_EQ(retire->deferred(), deferred + 1uLL);
	EXPECT_EQ(retire->ran(), ran);

	// A frame begun after the defer cannot gate it; once that frame ended and completed passed the tag, the buffer is released.
	const auto frame = retire->begin();
	retire->end(frame);
	retire->extract([]() -> u64 { return 1uLL; }, 1uLL);
	EXPECT_EQ(retire->ran(), ran + 1uLL);

	const auto taken = pool.takeUploads();
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions.front().dstOffset, 0uLL);
	EXPECT_EQ(taken.regions.front().size, (std::min)(pool.getPoolView()->memorySize(), pool.getPoolView()->size()));

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, TakeAfterGrowTargetsNewBufferWithFullRange) {

	using Pool = SparseInstancePooled<math::mat4>;

	auto pool = Pool { device() };
	pool.setup(1uL);
	pool.write(0uL, math::mat4 { 1.F });

	const auto n = static_cast<u32>(pool.getPoolView()->memorySize() / Pool::stride) + 1uL;
	std::ignore = pool.acquire(n);

	const auto taken = pool.takeUploads();
	EXPECT_EQ(taken.target, pool.getPoolView()->vkBuffer());
	EXPECT_EQ(taken.generation, pool.getPoolView()->generation());
	ASSERT_EQ(taken.regions.size(), 1uLL);
	EXPECT_EQ(taken.regions.front().dstOffset, 0uLL);
	EXPECT_EQ(taken.regions.front().size, (std::min)(pool.getPoolView()->memorySize(), pool.getPoolView()->size()));

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, AcquireGrowsWhenSizeIsExactMultipleOfStride) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	Pool pool { device() };
	pool.setup(1uL);

	EXPECT_EQ(pool.acquire().instanceIndex, 0uL);
	const auto second = pool.acquire();
	EXPECT_EQ(second.instanceIndex, 1uL);

	// Observable effect: size() covers the view; the fill additionally lets validation flag an out-of-range access.
	EXPECT_GE(pool.getPoolView()->size(), 2uLL * stride);
	EXPECT_LE(second.dataView->offset() + second.dataView->size(), pool.getPoolView()->size());
	fillView(device(), pool, *second.dataView);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, AcquireIndexBeyondSizeGrowsToCoverIt) {

	using Pool = SparseInstancePooled<math::mat4>;
	constexpr auto stride = Pool::stride;

	Pool pool { device() };
	pool.setup(1uL);

	constexpr u32 n = 1uL;
	const auto res = pool.acquire(n);
	EXPECT_GE(pool.getPoolView()->size(), (n + 1uLL) * stride);
	fillView(device(), pool, *res.dataView);

	pool.destroy();
}

TEST_F(SparseInstancePoolGpu, AcquireAfterExplicitIndexReturnsNewIndex) {

	using Pool = SparseInstancePooled<math::mat4>;

	Pool pool { device() };
	pool.setup(4uL);

	std::ignore = pool.acquire(5uL);
	EXPECT_EQ(pool.acquire().instanceIndex, 6uL);

	pool.destroy();
}

/**/

namespace {
	void fillView(ref<const sptr<Device>> device_, ref<SparseInstancePooled<math::mat4>> pool_, ref<const SparseBufferView> view_) {
		const auto queue = device_->transferQueue();
		auto cmd = queue->pool()->make();
		cmd.begin();
		cmd.vkCommandBuffer().fillBuffer(pool_.getPoolView()->vkBuffer(), view_.offset(), view_.size(), pattern);
		cmd.end();
		queue->submitWait(cmd);
		cmd.release();
	}
}
