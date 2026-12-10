#pragma once

#include "SplitAxis.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	struct DockSplit {
		u64 id = 0;
		SplitAxis axis = SplitAxis::eHorizontal;
		Vector<u64> children;
		Vector<float> fractions;
	};
}
