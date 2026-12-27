#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/** No Vulkan calls. A requeued frame needs no call: the next upload repeats copy and fill. */
	struct TableGrowth {
		u64 size = 0uLL;
		u64 generation = 0uLL;
		// Bytes of the last buffer with uploaded content, while its copy is pending.
		u64 sourceSize = 0uLL;
		bool pending = false;

		/** True if the buffer in place stays as copy source; else the caller retires it, a submitted frame may use it. */
		bool grow(const u64 size_);

		/** True if the copy source retires now. */
		bool accept();

		[[nodiscard]] u64 copySize() const;

		/** Zeroes [copySize(), copySize() + fillSize()), so unwritten records match the mirrors. */
		[[nodiscard]] u64 fillSize() const;
	};
}
