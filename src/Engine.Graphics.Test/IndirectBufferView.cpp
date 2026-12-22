#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	constexpr auto cmdSize = 16uL;

	TEST(IndirectBufferView, ExactFitPasses) {
		EXPECT_EQ(checkIndirect(16uLL, true, 0uLL, 1uL, cmdSize, cmdSize), IndirectViewError::eNone);
		EXPECT_EQ(checkIndirect(68uLL, true, 4uLL, 3uL, 8uL + cmdSize, cmdSize), IndirectViewError::eNone);
	}

	TEST(IndirectBufferView, ZeroCountSkipsRangeChecks) {
		EXPECT_EQ(checkIndirect(0uLL, true, 0uLL, 0uL, 0uL, cmdSize), IndirectViewError::eNone);
		EXPECT_EQ(checkIndirect(8uLL, true, 4uLL, 0uL, 3uL, cmdSize), IndirectViewError::eNone);
	}

	TEST(IndirectBufferView, PaddedStridePasses) {
		EXPECT_EQ(checkIndirect(16uLL + 32uLL * 3uLL, true, 0uLL, 4uL, 32uL, cmdSize), IndirectViewError::eNone);
	}

	TEST(IndirectBufferView, SingleCommandSkipsStrideChecks) {
		EXPECT_EQ(checkIndirect(64uLL, true, 0uLL, 1uL, 3uL, cmdSize), IndirectViewError::eNone);
	}

	TEST(IndirectBufferView, MissingUsageIsRejected) {
		EXPECT_EQ(checkIndirect(64uLL, false, 0uLL, 1uL, cmdSize, cmdSize), IndirectViewError::eMissingIndirectUsage);
	}

	TEST(IndirectBufferView, MisalignedOffsetIsRejected) {
		EXPECT_EQ(checkIndirect(64uLL, true, 2uLL, 1uL, cmdSize, cmdSize), IndirectViewError::eMisalignedOffset);
	}

	TEST(IndirectBufferView, MisalignedStrideIsRejected) {
		EXPECT_EQ(checkIndirect(256uLL, true, 0uLL, 2uL, 18uL, cmdSize), IndirectViewError::eMisalignedStride);
	}

	TEST(IndirectBufferView, StrideBelowCommandSizeIsRejected) {
		EXPECT_EQ(checkIndirect(256uLL, true, 0uLL, 2uL, 8uL, cmdSize), IndirectViewError::eStrideTooSmall);
	}

	TEST(IndirectBufferView, SingleCommandPastEndIsRejected) {
		EXPECT_EQ(checkIndirect(16uLL, true, 4uLL, 1uL, cmdSize, cmdSize), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, MultiDrawPastEndIsRejected) {
		EXPECT_EQ(checkIndirect(47uLL, true, 0uLL, 3uL, 16uL, cmdSize), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, OffsetBeyondBufferIsRejected) {
		EXPECT_EQ(checkIndirect(16uLL, true, 32uLL, 1uL, cmdSize, cmdSize), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, HugeOffsetDoesNotOverflow) {
		const auto nearMax = ~0uLL - 3uLL;
		EXPECT_EQ(checkIndirect(64uLL, true, nearMax, 1uL, cmdSize, cmdSize), IndirectViewError::eOutOfRange);
		EXPECT_EQ(checkIndirect(~0uLL, true, nearMax, 1uL, cmdSize, cmdSize), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, HugeStrideTimesCountDoesNotOverflow) {
		EXPECT_EQ(checkIndirect(1024uLL, true, 0uLL, ~0uL, ~0uL - 3uL, cmdSize), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, IndexedCommandRules) {
		constexpr auto size = IndirectBufferView::drawIndexedCommandSize;
		EXPECT_EQ(checkIndirect(20uLL, true, 0uLL, 1uL, size, size), IndirectViewError::eNone);
		EXPECT_EQ(checkIndirect(60uLL, true, 0uLL, 3uL, 20uL, size), IndirectViewError::eNone);
		EXPECT_EQ(checkIndirect(256uLL, true, 0uLL, 2uL, 16uL, size), IndirectViewError::eStrideTooSmall);
		// `offset + (count - 1) * stride + 20` is one byte past the end
		EXPECT_EQ(checkIndirect(63uLL, true, 4uLL, 3uL, 20uL, size), IndirectViewError::eOutOfRange);
	}

	TEST(IndirectBufferView, FactoriesReportTheCommandSize) {
		const auto indexed = IndirectBufferView::forDrawIndexed(nullptr, 60uLL, 0uLL, 3uL);
		EXPECT_EQ(indexed.stride, 20uL);
		EXPECT_EQ(indexed.commandSize, 20uL);

		Buffer buffer {};
		buffer.size = 16uLL;
		// `VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT`, without the Vulkan headers
		buffer.usageFlags.mask = 0x100uL;
		EXPECT_EQ(IndirectBufferView::forDraw(buffer, 0uLL, 1uL).commandSize, 16uL);
		EXPECT_EQ(IndirectBufferView::forDispatch(buffer, 0uLL).commandSize, 12uL);
		EXPECT_EQ(IndirectBufferView::forDispatch(nullptr, 12uLL, 0uLL).commandSize, 12uL);
	}

	TEST(IndirectCountView, SubRangesRoundUp) {
		const auto subRanges = [](const u32 count_) {
			return IndirectCountView { { nullptr, 0uLL, count_, 20uL, 20uL }, nullptr, 0uLL, 2uL }.subRanges();
		};
		EXPECT_EQ(subRanges(5uL), 3uL);
		EXPECT_EQ(subRanges(4uL), 2uL);
		EXPECT_EQ(subRanges(0uL), 0uL);
	}

	TEST(IndirectCountView, EveryRuleRejects) {
		const auto rule = [](const auto... args_) {
			const auto failed = checkIndirectCount(args_...);
			return std::string_view { failed ? failed : "" };
		};

		// commandsSize, offset, maxDrawCount, stride, countsSize, countOffset, drawCountLimit, deviceMax
		EXPECT_EQ(checkIndirectCount(100uLL, 0uLL, 5uL, 20uL, 12uLL, 0uLL, 2uL, 65535uL), nullptr);
		EXPECT_NE(rule(100uLL, 0uLL, 0uL, 20uL, 12uLL, 0uLL, 2uL, 65535uL).find("maxDrawCount is 0"), std::string_view::npos);
		EXPECT_NE(rule(104uLL, 2uLL, 5uL, 20uL, 12uLL, 0uLL, 2uL, 65535uL).find("offset-02710"), std::string_view::npos);
		EXPECT_NE(rule(100uLL, 0uLL, 1uL, 16uL, 12uLL, 0uLL, 2uL, 65535uL).find("stride-03142"), std::string_view::npos);
		EXPECT_NE(rule(200uLL, 0uLL, 5uL, 22uL, 12uLL, 0uLL, 2uL, 65535uL).find("stride-03142"), std::string_view::npos);
		EXPECT_NE(rule(99uLL, 0uLL, 5uL, 20uL, 12uLL, 0uLL, 2uL, 65535uL).find("maxDrawCount-03143"), std::string_view::npos);
		EXPECT_NE(rule(100uLL, 0uLL, 5uL, 20uL, 12uLL, 0uLL, 0uL, 65535uL).find("drawCountLimit is 0 or above maxDrawIndirectCount"), std::string_view::npos);
		EXPECT_NE(rule(100uLL, 0uLL, 5uL, 20uL, 12uLL, 0uLL, 3uL, 2uL).find("drawCountLimit is 0 or above maxDrawIndirectCount"), std::string_view::npos);
		EXPECT_NE(rule(100uLL, 0uLL, 5uL, 20uL, 16uLL, 2uLL, 2uL, 65535uL).find("countBufferOffset-02716"), std::string_view::npos);
		EXPECT_NE(rule(100uLL, 0uLL, 5uL, 20uL, 8uLL, 0uLL, 2uL, 65535uL).find("countBufferOffset-04129"), std::string_view::npos);
	}
}
