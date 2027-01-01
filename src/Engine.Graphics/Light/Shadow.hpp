#pragma once

#include <stddef.h>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	inline constexpr u8 cascadeCount = 4u;

	inline constexpr u32 noShadowLight = u32_max;

	struct alignas(alignof(float)) GlslDirectionalShadow {
		math::mat4 shadowViewProj[cascadeCount];
		f32 cascadeDepth[cascadeCount];

		u32 lightSlot = noShadowLight;
		u32 padding[3] {};
	};

	static_assert(alignof(GlslDirectionalShadow) == alignof(float));
	static_assert(offsetof(GlslDirectionalShadow, lightSlot) == sizeof(math::mat4) * cascadeCount + sizeof(f32) * cascadeCount);
	static_assert(sizeof(GlslDirectionalShadow) == 288uz, "std140 array stride");

	/**/

	struct alignas(alignof(u32)) GlslDirectionalShadowInfo {
		u32 shadowCount;
	};

	static_assert(sizeof(GlslDirectionalShadowInfo) == sizeof(u32));
}
