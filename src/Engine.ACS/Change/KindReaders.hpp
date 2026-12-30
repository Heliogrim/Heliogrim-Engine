#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/** Who wants a kind of component, one bit per reader. */
	struct KindReaders {
	public:
		u32 transform = 0u;
		u32 render = 0u;
	};
}
