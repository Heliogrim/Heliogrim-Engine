#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/** Low 32 bits of the change numbers of one component. */
	struct ChangeNumbers {
	public:
		u32 transform = 0u;
		u32 render = 0u;
	};
}
