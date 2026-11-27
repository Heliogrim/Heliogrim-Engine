#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/** The slots every scene graph is built from; blocks contribute to them. */
	[[nodiscard]] Shape makeSceneShape();
}
