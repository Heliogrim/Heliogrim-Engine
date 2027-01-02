#pragma once

// Excluded from the module interface; include from .cpp files of this bundle only

#include <Engine.Common/Math/MathDefaultDefine.hpp>

// u32 and f32 come from the import: a textual Types.hpp redefines them against module Engine.Common.
#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/** Segments of an arc of the given radius and angle span. */
	[[nodiscard]] inline u32 arcSegments(const f32 radius_, const f32 span_) noexcept {
		return math::clamp(static_cast<u32>(radius_ * span_ * 0.5F), 3u, 50u);
	}
}
