#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	enum class Lifetime : u8 {
		eImported,
		eTransient,
		ePersistent,
		eHistory,
		// A readback ring slot the renderer supplies per frame.
		eReadback
	};
}
