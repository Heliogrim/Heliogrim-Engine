module Engine.Cell;

import Engine.Common;
import std;

using namespace hg;

engine::cell::CellCoord engine::cell::cellOf(ref<const math::WorldPosition> position_, const f64 leafSize_) noexcept {
	const auto& p = position_.asDouble();
	return CellCoord {
		static_cast<s32>(std::nearbyint(p.x / leafSize_)),
		static_cast<s32>(std::nearbyint(p.z / leafSize_))
	};
}

math::WorldPosition engine::cell::cellOrigin(const CellCoord coord_, const f64 leafSize_) noexcept {
	return math::WorldPosition { math::dvec3 { coord_.x * leafSize_, 0.0, coord_.z * leafSize_ } };
}
