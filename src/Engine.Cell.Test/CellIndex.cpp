#include "pch.h"

/**/

#include "CellFixtures.hpp"

import Engine.Cell;
import Engine.Common;
import Engine.Level;

using namespace hg::engine;
using namespace hg;

namespace hg::test {
	static const auto levelA = LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL };

	[[nodiscard]] static cell::ManifestRow rowAt(s32 x_, s32 z_, u8 layer_, f32 yMin_ = 0.f, f32 yMax_ = 1.f) {
		return cell::ManifestRow {
			{ { x_, z_ }, cell::LayerId { layer_ } }, levelA, "cell", 10uLL, 1u, yMin_, yMax_
		};
	}

	TEST(CellIndex, AggregatesSumLeaves) {
		auto m = cell::CellManifest { 256.0 };
		m.upsert({ { { 0, 0 }, cell::surfaceLayer }, levelA, "a", 1000, 10, 0.f, 50.f });
		m.upsert({ { { 1, 1 }, cell::LayerId { 2u } }, levelA, "b", 500, 4, -200.f, -150.f });
		const auto idx = cell::CellIndex::build(m);
		const auto root = idx.node(1, { 0, 0 });
		ASSERT_TRUE(root.has_value());
		EXPECT_EQ(root->cellCount, 2u);
		EXPECT_EQ(root->packageBytes, 1500uLL);
		EXPECT_EQ(root->actorCount, 14u);
		EXPECT_EQ(root->residentCount, 0u);
		EXPECT_EQ(root->layerMask, (1uLL << 0) | (1uLL << 2));
		EXPECT_EQ(root->yMin, -200.f);
		EXPECT_EQ(root->yMax, 50.f);
	}

	TEST(CellIndex, EmptyLeavesHaveNoNode) {
		auto m = cell::CellManifest { 256.0 };
		m.upsert({ { { 0, 0 }, cell::surfaceLayer }, levelA, "a", 1, 1, 0.f, 1.f });
		const auto idx = cell::CellIndex::build(m);
		EXPECT_FALSE(idx.node(0, { 1, 0 }).has_value());
		EXPECT_FALSE(idx.node(2, { 1, 1 }).has_value());
	}

	TEST(CellIndex, RemoveAndResidencyUpdateAggregates) {
		auto m = cell::CellManifest { 256.0 };
		const auto a = rowAt(0, 0, 0u);
		const auto b = rowAt(1, 1, 0u);
		m.upsert(cell::ManifestRow { a });
		m.upsert(cell::ManifestRow { b });
		auto idx = cell::CellIndex::build(m);
		ASSERT_EQ(idx.node(1, { 0, 0 })->cellCount, 2u);

		idx.remove(b);
		EXPECT_EQ(idx.node(0, { 0, 0 })->cellCount, 1u);
		EXPECT_EQ(idx.node(1, { 0, 0 })->cellCount, 1u);
		EXPECT_FALSE(idx.node(0, { 1, 1 }).has_value());

		idx.setResident(a.key, true);
		EXPECT_EQ(idx.node(0, { 0, 0 })->residentCount, 1u);
		EXPECT_EQ(idx.node(1, { 0, 0 })->residentCount, 1u);
		idx.setResident(a.key, false);
		EXPECT_EQ(idx.node(1, { 0, 0 })->residentCount, 0u);
	}

	TEST(CellIndex, RadiusWalkMatchesBruteForce) {
		auto rng = std::mt19937_64 { 1234uLL };
		auto coordDist = std::uniform_int_distribution<s32> { -40, 40 };
		auto layerDist = std::uniform_int_distribution<u32> { 0u, 2u };
		auto posDist = std::uniform_real_distribution<f64> { -10000.0, 10000.0 };
		auto radiusDist = std::uniform_real_distribution<f64> { 0.0, 3000.0 };

		auto m = cell::CellManifest { 256.0 };
		for (auto i = 0; i < 1000; ++i) {
			m.upsert(rowAt(coordDist(rng), coordDist(rng), static_cast<u8>(layerDist(rng))));
		}
		const auto idx = cell::CellIndex::build(m);

		for (auto i = 0; i < 50; ++i) {
			const auto centre = at(posDist(rng), 0.0, posDist(rng));
			const auto radius = radiusDist(rng);

			auto expected = DenseMap<cell::CellKey, f64> {};
			for (const auto& [key, row] : m.rows()) {
				const auto d = cell::cellDistance(centre, key.coord, 256.0);
				if (d <= radius) {
					expected.insert_or_assign(key, d);
				}
			}

			auto actual = DenseMap<cell::CellKey, f64> {};
			idx.forEachInRadius(
				centre,
				radius,
				[&actual](cell::CellKey key_, f64 distance_) {
					EXPECT_TRUE(actual.insert_or_assign(key_, distance_).second);
				}
			);

			ASSERT_EQ(actual.size(), expected.size());
			for (const auto& [key, d] : expected) {
				const auto it = actual.find(key);
				ASSERT_NE(it, actual.end());
				EXPECT_EQ(it->second, d);
			}
		}
	}

	TEST(CellIndex, NegativeCoordinatesGroupUnderOneParent) {
		auto m = cell::CellManifest { 256.0 };
		m.upsert(rowAt(-1, -1, 0u));
		m.upsert(rowAt(-2, -2, 0u));
		const auto idx = cell::CellIndex::build(m);
		ASSERT_TRUE(idx.node(1, { -1, -1 }).has_value());
		EXPECT_EQ(idx.node(1, { -1, -1 })->cellCount, 2u);
	}

	TEST(CellIndex, NegativeLeafAggregatesIntoParent) {
		auto m = cell::CellManifest { 256.0 };
		m.upsert(rowAt(0, 0, 0u));
		auto idx = cell::CellIndex::build(m);
		idx.add(rowAt(-3, -5, 1u, -10.f, 10.f));

		const auto top = idx.node(3, { -1, -1 });
		ASSERT_TRUE(top.has_value());
		EXPECT_EQ(top->cellCount, 1u);
		EXPECT_EQ(idx.node(1, { -2, -3 })->cellCount, 1u);
		EXPECT_EQ(idx.node(2, { -1, -2 })->layerMask, 1uLL << 1);
	}

	TEST(CellIndex, BoxWalkRelativeToAnchor) {
		auto m = cell::CellManifest { 256.0 };
		for (auto z = 8; z <= 12; ++z) {
			for (auto x = 8; x <= 12; ++x) {
				m.upsert(rowAt(x, z, 0u));
			}
		}
		const auto idx = cell::CellIndex::build(m);

		auto seen = DenseSet<cell::CellCoord> {};
		idx.forEachInBox(
			{ 10, 10 },
			math::fvec3 { -138.f, 0.f, -138.f },
			math::fvec3 { 300.f, 10.f, 10.f },
			[&seen](cell::CellKey key_) {
				seen.insert(key_.coord);
			}
		);

		const auto want = std::array<cell::CellCoord, 6> {
			cell::CellCoord { 9, 9 }, { 9, 10 }, { 10, 9 }, { 10, 10 }, { 11, 9 }, { 11, 10 }
		};
		EXPECT_EQ(seen.size(), want.size());
		for (const auto& c : want) {
			EXPECT_TRUE(seen.contains(c));
		}
	}
}
