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
}
