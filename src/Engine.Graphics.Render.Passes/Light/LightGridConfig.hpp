#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	/** Sizes the buffers of the light grid, so it must not change once the graph is built. */
	struct LightGridConfig {
		/** Local lights one view can light with, at most 4096. */
		u32 maxVisibleLights = 4096uL;
		/** Light ids the shared pool holds per cell on average, 8 to 128. */
		u32 density = 32uL;
	};
}
