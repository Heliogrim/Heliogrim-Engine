#pragma once

#include "PanelId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	struct DockStack {
		u64 id = 0;
		Vector<PanelId> panels;
		u32 active = 0;
	};
}
