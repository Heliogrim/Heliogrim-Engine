#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	enum class NoticeSeverity : u8 {
		eInfo,
		eSuccess,
		eWarning,
		eError
	};
}
