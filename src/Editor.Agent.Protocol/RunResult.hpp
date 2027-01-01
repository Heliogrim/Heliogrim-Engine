#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::agent {
	struct RunResult {
		s32 exit = 0;
		String out;
		String err;
	};
}
