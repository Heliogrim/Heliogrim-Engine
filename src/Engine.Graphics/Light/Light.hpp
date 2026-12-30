#pragma once

#include "LightType.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	struct alignas(alignof(float)) GlslLight {
		// color * intensity
		math::fvec4 luminance;
		math::fvec4 position;
		math::fvec4 direction;

		float limit;
		LightType type;
		// cosines of the cone half angles, spot lights only
		float cosInner;
		float cosOuter;
	};

	//static_assert(sizeof(GlslLight) == sizeof(float) * 10);
	static_assert(sizeof(GlslLight) == sizeof(float) * 16);

	/**/

	struct alignas(alignof(u32)) GlslSceneLightInfo {
		u32 lightCount;
	};

	static_assert(sizeof(GlslSceneLightInfo) == sizeof(u32));
}
