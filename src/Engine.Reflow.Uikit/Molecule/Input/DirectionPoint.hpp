#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/** Where a direction shows on the disc of a globe seen from the south. */
	struct DirectionPoint {
		/** In radii from the centre, y up. */
		math::dvec2 offset;
		/** On the southern half; the poles, east and west count as front. */
		bool front;
	};
}
