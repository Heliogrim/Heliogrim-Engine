#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	enum class DialogRole : u8 {
		ePrimary,
		eCancel,
		eDestructive,
		eOther
	};
}
