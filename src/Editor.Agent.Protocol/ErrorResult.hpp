#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** A JSON-RPC error; only for faults of the frame level. */
	struct ErrorResult {
		s32 code = 0;
		String message;
	};
}
