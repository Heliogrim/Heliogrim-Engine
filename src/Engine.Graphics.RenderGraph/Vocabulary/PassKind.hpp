#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	enum class PassKind : u8 {
		eGraphics,
		eCompute,
		eTransfer,
		ePresent,
		eRayTracing
	};
}
