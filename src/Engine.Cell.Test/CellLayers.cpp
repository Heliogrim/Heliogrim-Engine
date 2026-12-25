#include "pch.h"

/**/

#include "CellFixtures.hpp"

import Engine.Cell;
import Engine.Common;
import Engine.Level;

using namespace hg::engine;
using namespace hg;

namespace hg::test {
	static const auto layersLevel = LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL };

	[[nodiscard]] static cell::CellKey keyOf(s32 x_, s32 z_, u8 layer_) {
		return cell::CellKey { { x_, z_ }, cell::LayerId { layer_ } };
	}

	static void addRow(ref<cell::CellManifest> m_, s32 x_, s32 z_, u8 layer_) {
		m_.upsert(cell::ManifestRow { keyOf(x_, z_, layer_), layersLevel, "cell", 10uLL, 1u, -500.f, 50.f });
	}

	[[nodiscard]] static cell::CellManifest layeredManifest() {
		auto m = cell::CellManifest { 256.0 };
		(void)m.addLayer({ cell::LayerId { 1u }, "caves", -120.f, -20.f });
		(void)m.addLayer({ cell::LayerId { 2u }, "deep", -400.f, -200.f });
		m.addConnection({ keyOf(0, 0, 0u), keyOf(0, 0, 1u), math::fvec3 { 100.f, -30.f, 100.f }, math::fvec3 { 110.f, 5.f, 110.f } });
		m.addConnection({ keyOf(0, 0, 1u), keyOf(1, 0, 2u), math::fvec3 { 0.f, -300.f, 0.f }, math::fvec3 { 1.f, -299.f, 1.f } });
		m.addConnection({ keyOf(1, 0, 2u), keyOf(1, 0, 3u), math::fvec3 { 0.f, -300.f, 0.f }, math::fvec3 { 1.f, -299.f, 1.f } });
		return m;
	}

	TEST(CellLayers, CurrentByBand) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(50, -60, 50), None), (cell::LayerId { 1u }));
		EXPECT_EQ(picker.current(at(50, 10, 50), None), cell::surfaceLayer);
	}

	TEST(CellLayers, StickyInsideMargin) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(50, -17, 50), Some(cell::LayerId { 1u })), (cell::LayerId { 1u }));
	}

	TEST(CellLayers, LeavesBandBeyondMargin) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(50, -15, 50), Some(cell::LayerId { 1u })), cell::surfaceLayer);
	}

	TEST(CellLayers, PortalPassSwitchesLayer) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(105, -25, 105), Some(cell::surfaceLayer)), (cell::LayerId { 1u }));
	}

	TEST(CellLayers, PortalIsIdempotent) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };

		const auto inside = at(105, -25, 105);
		const auto first = picker.current(inside, Some(cell::surfaceLayer));
		EXPECT_EQ(picker.current(inside, Some(first)), first);
		EXPECT_EQ(picker.current(at(105, -22, 105), Some(first)), first);

		/* Just outside the box (x past 110) the band rules apply again. */
		EXPECT_EQ(picker.current(at(115, 0, 105), Some(first)), cell::surfaceLayer);
	}

	TEST(CellLayers, PortalReturnsToSurface) {
		const auto m = layeredManifest();
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(105, 0, 105), Some(cell::LayerId { 1u })), cell::surfaceLayer);
	}

	TEST(CellLayers, OverlappingPortalsAreIdempotent) {
		auto m = layeredManifest();
		/* Second box overlaps the surface-caves box and joins caves with deep. */
		m.addConnection({ keyOf(0, 0, 1u), keyOf(0, 0, 2u), math::fvec3 { 104.f, -450.f, 104.f }, math::fvec3 { 108.f, 5.f, 108.f } });
		const auto picker = cell::LayerPicker { m };

		for (const auto y : { 0.0, -60.0, -300.0 }) {
			const auto pos = at(105, y, 105);
			for (const auto prev : { cell::surfaceLayer, cell::LayerId { 1u }, cell::LayerId { 2u } }) {
				const auto once = picker.current(pos, Some(prev));
				EXPECT_EQ(picker.current(pos, Some(once)), once);
				EXPECT_EQ(once, picker.current(pos, Some(cell::surfaceLayer)));
			}
		}
	}

	TEST(CellLayers, BandOverridePerCell) {
		auto m = layeredManifest();
		m.setBand({ keyOf(0, 0, 1u), -300.f, -250.f });
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(50, -280, 50), None), (cell::LayerId { 1u }));
	}

	TEST(CellLayers, NarrowestBandWinsOverlap) {
		auto m = layeredManifest();
		(void)m.addLayer({ cell::LayerId { 4u }, "narrow", -350.f, -300.f });
		const auto picker = cell::LayerPicker { m };
		EXPECT_EQ(picker.current(at(50, -320, 50), None), (cell::LayerId { 4u }));
		EXPECT_EQ(picker.current(at(50, -250, 50), None), (cell::LayerId { 2u }));
	}

	TEST(CellLayers, ConnectedWithinHops) {
		auto m = layeredManifest();
		addRow(m, 0, 0, 0u);
		addRow(m, 0, 0, 1u);
		addRow(m, 1, 0, 2u);
		addRow(m, 1, 0, 3u);
		const auto idx = cell::CellIndex::build(m);
		const auto picker = cell::LayerPicker { m };

		auto picked = DenseMap<cell::CellKey, u32> {};
		picker.pick(at(0, 0, 0), cell::surfaceLayer, 5000.0, idx, [&picked](cell::CellKey key_, f64) { ++picked[key_]; });

		EXPECT_EQ(picked[keyOf(0, 0, 1u)], 1u);
		EXPECT_EQ(picked[keyOf(1, 0, 2u)], 1u);
		EXPECT_EQ(picked.count(keyOf(1, 0, 3u)), 0uz);
	}

	TEST(CellLayers, SurfaceRingUnderground) {
		auto m = cell::CellManifest { 256.0 };
		(void)m.addLayer({ cell::LayerId { 1u }, "caves", -120.f, -20.f });
		for (auto z = 3; z <= 7; ++z) {
			for (auto x = 3; x <= 7; ++x) {
				addRow(m, x, z, 0u);
			}
		}
		addRow(m, 5, 5, 1u);
		const auto idx = cell::CellIndex::build(m);
		const auto picker = cell::LayerPicker { m };

		auto surface = DenseSet<cell::CellCoord> {};
		picker.pick(
			at(5 * 256.0, -60, 5 * 256.0),
			cell::LayerId { 1u },
			2000.0,
			idx,
			[&surface](cell::CellKey key_, f64) {
				if (key_.layer == cell::surfaceLayer) {
					surface.insert(key_.coord);
				}
			}
		);

		EXPECT_EQ(surface.size(), 9uz);
		EXPECT_TRUE(surface.contains({ 4, 4 }));
		EXPECT_TRUE(surface.contains({ 6, 6 }));
		EXPECT_FALSE(surface.contains({ 3, 5 }));
	}

	TEST(CellLayers, VerticalDistanceRanksDeepCaveBehindNearSurface) {
		auto m = layeredManifest();
		addRow(m, 0, 0, 0u);
		addRow(m, 1, 0, 0u);
		addRow(m, 0, 0, 2u);
		m.addConnection({ keyOf(0, 0, 0u), keyOf(0, 0, 2u), math::fvec3 { 0.f }, math::fvec3 { 1.f } });
		const auto idx = cell::CellIndex::build(m);
		const auto picker = cell::LayerPicker { m };

		auto distances = DenseMap<cell::CellKey, f64> {};
		picker.pick(at(28, 0, 0), cell::surfaceLayer, 5000.0, idx, [&distances](cell::CellKey key_, f64 d_) { distances[key_] = d_; });

		ASSERT_TRUE(distances.contains(keyOf(0, 0, 2u)));
		ASSERT_TRUE(distances.contains(keyOf(1, 0, 0u)));
		EXPECT_GT(distances[keyOf(0, 0, 2u)], distances[keyOf(1, 0, 0u)]);
	}

	TEST(CellLayers, AddLayerRefusesSixtyFifth) {
		auto m = cell::CellManifest { 256.0 };
		EXPECT_FALSE(m.addLayer({ cell::LayerId { 64u }, "too-many", 0.f, 1.f }).has_value());
		EXPECT_TRUE(m.addLayer({ cell::LayerId { 63u }, "last", 0.f, 1.f }).has_value());
		EXPECT_FALSE(m.addLayer({ cell::LayerId { 63u }, "dup", 0.f, 1.f }).has_value());
		EXPECT_FALSE(m.addLayer({ cell::surfaceLayer, "dup", 0.f, 1.f }).has_value());
	}
}
