#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	struct LightGridParams {
		math::mat4 view;
		/** Pixel to slope: `x / z = pixel.x * slope.x + slope.z`, y with `slope.y` and `slope.w`. */
		math::fvec4 slope;
		math::fvec2 size;
		math::uivec2 tiles;
		u32 lightCount;
		u32 maxVisibleLights;
		u32 poolWords;
		float sliceNear;
		float sliceScale;
		std::array<u32, 3uz> padding {};
	};

	static_assert(sizeof(LightGridParams) == 128uz);
}
