#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	struct CascadeSplitValue {
		// The far depths of all cascades but the last, in metres; a border which does not exist is 0
		std::array<::hg::f32, 3> borders {};
		// Blends the spacing of the borders, 0 linear and 1 logarithmic
		::hg::f32 lambda = 0.F;

		[[nodiscard]] bool operator==(const CascadeSplitValue&) const = default;
	};
}
