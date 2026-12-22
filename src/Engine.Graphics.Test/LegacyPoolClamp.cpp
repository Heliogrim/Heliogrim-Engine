#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;

using namespace hg;
using namespace hg::engine::graphics;

namespace hg::test {
	namespace {
		constexpr auto kib = 1024uLL;
		constexpr auto gib = kib * kib * kib;
		constexpr auto vertexSize = 52uLL;
		constexpr auto indexSize = 4uLL;
		constexpr auto vertexRequest = 52uLL * gib;
		constexpr auto indexRequest = 4uLL * gib;
	}

	TEST(LegacyPoolClamp, NvidiaLikeClampsToTwoGiB) {
		constexpr auto buffer = 1024uLL * gib;
		constexpr auto range = 4294967295uLL;

		EXPECT_EQ(legacyPoolReservation(vertexRequest, buffer, range, vertexSize), 2147483624uLL);
		EXPECT_EQ(legacyPoolReservation(vertexRequest, buffer, range, vertexSize) / vertexSize, 41297762uLL);
		EXPECT_EQ(legacyPoolReservation(indexRequest, buffer, range, indexSize), 2147483648uLL);
	}

	TEST(LegacyPoolClamp, LavapipeClampsToStorageRange) {
		constexpr auto buffer = 4294967295uLL;
		constexpr auto range = 1uLL << 27uLL;

		EXPECT_EQ(legacyPoolReservation(vertexRequest, buffer, range, vertexSize), 134217720uLL);
		EXPECT_EQ(legacyPoolReservation(vertexRequest, buffer, range, vertexSize) / vertexSize, 2581110uLL);
		EXPECT_EQ(legacyPoolReservation(indexRequest, buffer, range, indexSize), 134217728uLL);
		EXPECT_EQ(legacyPoolReservation(indexRequest, buffer, range, indexSize) / indexSize, 33554432uLL);
	}

	TEST(LegacyPoolClamp, SmallRequestIsUnchanged) {
		EXPECT_EQ(legacyPoolReservation(520uLL, 1024uLL * gib, 4294967295uLL, vertexSize), 520uLL);
		EXPECT_EQ(legacyPoolReservation(64uLL, 1024uLL * gib, 4294967295uLL, indexSize), 64uLL);
	}

	TEST(LegacyPoolClamp, MaxBufferSizeClampsInWholeElements) {
		const auto size = legacyPoolReservation(vertexRequest, gib + 7uLL, 4294967295uLL, vertexSize);

		EXPECT_EQ(size, (gib + 7uLL) / vertexSize * vertexSize);
		EXPECT_EQ(size % vertexSize, 0uLL);
	}
}
