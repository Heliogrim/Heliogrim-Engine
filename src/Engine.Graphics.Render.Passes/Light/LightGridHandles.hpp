#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics.RenderGraph;
#endif

namespace hg::engine::render::graph {
	struct LightGridHandles {
		/** Pool slots: `maxDirectionalLights` directional ones, then the visible local lights in slot order. */
		ResourceHandle list;
		/** Per cell the first pool word and the light count. */
		ResourceHandle cells;
		/** Two 16 bit indices into the visible lights per word, ascending inside a cell. */
		ResourceHandle pool;
		ResourceHandle state;
	};
}
