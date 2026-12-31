#pragma once

#include "PropertyContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	/* The rows of a section below its fold. */
	struct AdvancedProperty {
		u32 count;
		String hint;
		view_fn view;
	};
}
