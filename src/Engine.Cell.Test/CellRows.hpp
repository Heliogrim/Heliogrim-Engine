#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Cell;
import Engine.Common;
import Engine.Level;
import std;
#endif

namespace hg::test {
	inline const LevelGuid testLevel = LevelGuid { 1u, u16 { 2u }, u16 { 2u }, 3uLL };

	[[nodiscard]] inline engine::cell::CellKey keyOf(
		const s32 x_,
		const s32 z_,
		const engine::cell::LayerId layer_ = engine::cell::surfaceLayer
	) {
		return engine::cell::CellKey { engine::cell::CellCoord { x_, z_ }, layer_ };
	}

	[[nodiscard]] inline engine::cell::CellKey keyOf(const s32 x_, const s32 z_, const u8 layer_) {
		return keyOf(x_, z_, engine::cell::LayerId { layer_ });
	}

	[[nodiscard]] inline engine::cell::ManifestRow rowOf(
		const engine::cell::CellKey key_,
		const LevelGuid level_ = testLevel,
		const f32 yMin_ = 0.F,
		const f32 yMax_ = 1.F
	) {
		return engine::cell::ManifestRow {
			.key = key_,
			.level = level_,
			.locator = "cell",
			.packageBytes = 10uLL,
			.actorCount = 1u,
			.yMin = yMin_,
			.yMax = yMax_
		};
	}
}
