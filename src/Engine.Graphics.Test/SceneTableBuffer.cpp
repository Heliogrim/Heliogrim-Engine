#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Logging;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace {
	[[nodiscard]] TableGrowth uploaded();
}

namespace hg::test {
	TEST(TableBufferGrowth, CapacityGrowsByFactorAndRoundsToStep) {
		EXPECT_EQ(grownCapacity(0uLL, 10uLL, 1.5F, 256uLL, 1000uLL), 256uLL);
		EXPECT_EQ(grownCapacity(256uLL, 257uLL, 1.5F, 256uLL, 1000uLL), 512uLL);
		EXPECT_EQ(grownCapacity(256uLL, 700uLL, 1.5F, 256uLL, 1000uLL), 768uLL);
		EXPECT_EQ(grownCapacity(256uLL, 256uLL, 1.5F, 256uLL, 1000uLL), 256uLL);
	}

	TEST(TableBufferGrowth, CapacityStopsAtTheMaximum) {
		EXPECT_EQ(grownCapacity(512uLL, 900uLL, 1.5F, 256uLL, 1000uLL), 1000uLL);
		EXPECT_EQ(grownCapacity(1000uLL, 1200uLL, 1.5F, 256uLL, 1000uLL), 1000uLL);
	}

	TEST(TableBufferGrowth, FirstCreationOnlyFills) {
		auto growth = TableGrowth {};

		EXPECT_FALSE(growth.grow(16uLL));
		EXPECT_EQ(growth.generation, 1uLL);
		EXPECT_EQ(growth.copySize(), 0uLL);
		EXPECT_EQ(growth.fillSize(), 16uLL);
		EXPECT_FALSE(growth.accept());
		EXPECT_EQ(growth.fillSize(), 0uLL);
	}

	TEST(TableBufferGrowth, OneGrowthCopiesAndRetiresOnAccept) {
		auto growth = uploaded();

		EXPECT_TRUE(growth.grow(32uLL));
		EXPECT_EQ(growth.generation, 2uLL);
		EXPECT_EQ(growth.copySize(), 16uLL);
		EXPECT_EQ(growth.fillSize(), 16uLL);
		EXPECT_TRUE(growth.accept());
		EXPECT_EQ(growth.copySize(), 0uLL);
		EXPECT_EQ(growth.fillSize(), 0uLL);
		EXPECT_FALSE(growth.accept());
	}

	TEST(TableBufferGrowth, TwoGrowthsBeforeOneFrameKeepTheUploadedSource) {
		auto growth = uploaded();

		EXPECT_TRUE(growth.grow(32uLL));
		EXPECT_FALSE(growth.grow(64uLL));
		EXPECT_EQ(growth.generation, 3uLL);
		EXPECT_EQ(growth.copySize(), 16uLL);
		EXPECT_EQ(growth.fillSize(), 48uLL);
		EXPECT_TRUE(growth.accept());
	}

	TEST(TableBufferGrowth, DroppedFirstCreationHasNoSource) {
		auto growth = TableGrowth {};

		EXPECT_FALSE(growth.grow(16uLL));
		EXPECT_FALSE(growth.grow(32uLL));
		EXPECT_EQ(growth.copySize(), 0uLL);
		EXPECT_EQ(growth.fillSize(), 32uLL);
		EXPECT_FALSE(growth.accept());
	}

	TEST(TableBufferGrowth, RequeuedRunsAreTakenAgain) {
		auto mirror = TableMirror<u32> {};
		mirror.grow(8uL);
		mirror.write(2uL, 7uL);
		auto dropped = TableUpload {};
		takeRunsInto(dropped, mirror);

		requeueRuns(mirror, dropped);
		auto again = TableUpload {};
		takeRunsInto(again, mirror);

		ASSERT_EQ(again.regions.size(), 1uz);
		EXPECT_EQ(again.regions[0].dstOffset, 8uLL);
		EXPECT_EQ(again.regions[0].size, 4uLL);
		EXPECT_EQ(again.bytes.size(), 4uz);
	}

	TEST(TableBufferGrowth, GrowthBetweenTakeAndRequeueKeepsSourceAndRuns) {
		auto growth = uploaded();
		auto mirror = TableMirror<u32> {};
		mirror.grow(8uL);
		mirror.write(2uL, 7uL);
		EXPECT_TRUE(growth.grow(32uLL));
		auto taken = TableUpload {};
		takeRunsInto(taken, mirror);

		EXPECT_FALSE(growth.grow(64uLL));
		mirror.grow(16uL);
		requeueRuns(mirror, taken);
		auto again = TableUpload {};
		takeRunsInto(again, mirror);

		EXPECT_EQ(growth.copySize(), 16uLL);
		EXPECT_EQ(growth.fillSize(), 48uLL);
		ASSERT_EQ(again.regions.size(), 1uz);
		EXPECT_EQ(again.regions[0].dstOffset, 8uLL);
	}

	TEST(TableBufferGrowth, FailedGrowthKeepsTheBuffer) {
		Logger::setup();
		const auto shape = TableShape { .name = "test", .stride = sizeof(u32) };
		auto buffer = TableBuffer {};
		auto queue = RetireQueue {};
		ASSERT_TRUE(buffer.reserve(queue, sptr<Device> {}, 4uLL, shape));

		EXPECT_FALSE(buffer.reserve(queue, 64uLL, shape, [](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; }));
		auto kept = TableUpload {};
		buffer.describe(kept);
		EXPECT_EQ(kept.size, 16uLL);
		EXPECT_EQ(kept.generation, 1uLL);
		EXPECT_EQ(buffer.generation(), 1uLL);

		EXPECT_TRUE(buffer.reserve(queue, sptr<Device> {}, 64uLL, shape));
		auto grown = TableUpload {};
		buffer.describe(grown);
		EXPECT_EQ(grown.size, 256uLL);
		EXPECT_EQ(grown.generation, 2uLL);
		Logger::destroy();
	}

	TEST(TableBufferGrowth, DroppedPendingBufferIsRetired) {
		const auto shape = TableShape { .name = "test", .stride = sizeof(u32) };
		auto queue = RetireQueue {};
		auto buffer = TableBuffer {};
		ASSERT_TRUE(buffer.reserve(queue, sptr<Device> {}, 4uLL, shape));
		EXPECT_EQ(queue.deferred(), 0uLL);
		buffer.accept(queue);
		ASSERT_TRUE(buffer.reserve(queue, sptr<Device> {}, 64uLL, shape));
		EXPECT_EQ(queue.deferred(), 0uLL);

		// no accept: the batch of the buffer above was requeued, its frame may be submitted
		ASSERT_TRUE(buffer.reserve(queue, sptr<Device> {}, 1000uLL, shape));
		EXPECT_EQ(queue.deferred(), 1uLL);
		EXPECT_EQ(queue.ran(), 0uLL);

		buffer.accept(queue);
		EXPECT_EQ(queue.deferred(), 2uLL);
		EXPECT_EQ(queue.ran(), 0uLL);
		queue.drain();
		EXPECT_EQ(queue.ran(), 2uLL);
	}

	TEST(TableBufferGrowthDeathTest, FailedFirstAllocationPanics) {
		const auto shape = TableShape { .name = "test", .stride = sizeof(u32) };
		auto buffer = TableBuffer {};
		const auto fail = [](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; };
		auto queue = RetireQueue {};

		EXPECT_DEATH(
			static_cast<void>(buffer.reserve(queue, 4uLL, shape, fail)),
			"Failed to allocate 16 bytes for the table buffer 'test'"
		);
	}
}

/**/

namespace {
	TableGrowth uploaded() {
		auto growth = TableGrowth {};
		std::ignore = growth.grow(16uLL);
		std::ignore = growth.accept();
		return growth;
	}
}
