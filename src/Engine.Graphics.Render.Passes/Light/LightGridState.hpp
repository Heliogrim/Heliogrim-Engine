#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	/** The shaders index the fields by number, in this order. */
	struct LightGridState {
		u32 visibleLights;
		u32 directionalLights;
		u32 droppedVisible;
		u32 droppedDirectional;
		u32 poolWords;
		u32 droppedCells;
		/** Set by the passes that ran; readers treat a grid that was not built as empty. */
		u32 tested;
		u32 built;
	};
}
