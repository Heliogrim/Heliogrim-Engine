#include "pch.h"

/**/

#include "FakeStreaming.hpp"

import Engine.Cell;
import Engine.Common;
import Engine.Level;

using namespace hg::engine;
using namespace hg;

namespace hg::test {
	TEST(CellGrid, CellOfCentredNearOrigin) {
		EXPECT_EQ(cell::cellOf(at(-0.5, 0.0, 0.0), 256.0), (cell::CellCoord { 0, 0 }));
		EXPECT_EQ(cell::cellOf(at(-128.0001, 9e3, 128.0001), 256.0), (cell::CellCoord { -1, 1 }));
	}

	TEST(CellGrid, CellOfTiesToEven) {
		EXPECT_EQ(cell::cellOf(at(128.0, 0.0, -128.0), 256.0), (cell::CellCoord { 0, 0 }));
		EXPECT_EQ(cell::cellOf(at(384.0, 0.0, 0.0), 256.0), (cell::CellCoord { 2, 0 }));
	}

	TEST(CellGrid, CellOfOtherLeafSize) {
		EXPECT_EQ(cell::cellOf(at(130.0, 0.0, -1.0), 64.0), (cell::CellCoord { 2, 0 }));
	}

	TEST(CellGrid, CellOriginIsCentreAndRoundTrips) {
		EXPECT_EQ(cell::cellOrigin({ 1, -1 }, 256.0).asDouble().x, 256.0);
		for (const auto c : { cell::CellCoord { 0, 0 }, cell::CellCoord { -3, 7 }, cell::CellCoord { 2'000'000, -2'000'000 } }) {
			EXPECT_EQ(cell::cellOf(cell::cellOrigin(c, 256.0), 256.0), c);
			EXPECT_EQ(cell::cellOrigin(c, 256.0).asDouble().y, 0.0);
		}
	}

	TEST(CellGrid, LeafSizeIsPowerOfTwoTileMultiple) {
		EXPECT_TRUE(cell::validLeafSize(64.0) && cell::validLeafSize(256.0) && cell::validLeafSize(512.0));
		EXPECT_FALSE(cell::validLeafSize(192.0) || cell::validLeafSize(32.0) || cell::validLeafSize(0.0));
	}

	TEST(CellGrid, KeyHashDistinguishesLayer) {
		auto set = DenseSet<cell::CellKey> {};
		set.insert({ { 1, 2 }, cell::surfaceLayer });
		set.insert({ { 1, 2 }, cell::LayerId { 1u } });
		EXPECT_EQ(set.size(), 2uLL);
	}
}
