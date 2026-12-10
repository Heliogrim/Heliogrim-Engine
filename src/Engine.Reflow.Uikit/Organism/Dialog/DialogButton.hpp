#pragma once

#include "DialogRole.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	struct DialogButton {
		String label;
		DialogRole role = DialogRole::eOther;
	};
}
