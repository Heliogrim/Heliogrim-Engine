#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::test {
	[[nodiscard]] inline math::WorldPosition at(const f64 x_, const f64 y_, const f64 z_) noexcept {
		return math::WorldPosition { math::dvec3 { x_, y_, z_ } };
	}
}
