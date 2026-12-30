#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics.RenderGraph;
#endif

namespace hg::engine::render::graph {
	/** Effects of the three compute passes, null if a shader does not parse. */
	struct LightGridEffects {
		EffectRef test;
		EffectRef compact;
		EffectRef grid;
	};
}
