#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/** A byte range of a destination buffer; both values are multiples of 4 for transfer copies. */
	struct BufferRegion {
		u64 dstOffset;
		u64 size;
	};
}
