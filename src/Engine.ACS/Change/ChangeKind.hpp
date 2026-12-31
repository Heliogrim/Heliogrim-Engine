#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/** What changed in a component. The order is that of the numbers in a group of a `NumberPage`. */
	enum class ChangeKind : u8 {
		eTransform,
		// Any other stored value of the component.
		eValue
	};
}
