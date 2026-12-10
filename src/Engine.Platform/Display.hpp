#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::platform {
	struct DisplayInfo {
		String name;
		math::ivec2 offset;
		math::ivec2 size;
		math::ivec2 workOffset;
		math::ivec2 workSize;
		float scale;
		bool primary;
	};
}
