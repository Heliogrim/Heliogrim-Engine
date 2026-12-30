#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/** Shared with the ASL side (`LIGHT_*`). A released slot of the light pool reads as zero, so 0 is no light. */
	enum class LightType : u32 {
		eNone = 0uL,
		eDirectional = 1uL,
		ePoint = 2uL,
		eSpot = 3uL
	};
}
