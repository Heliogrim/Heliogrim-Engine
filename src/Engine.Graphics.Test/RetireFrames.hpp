#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::test {
	inline void frames(ref<engine::graphics::RetireQueue> queue_, const u32 count_ = 1u) {
		for (auto i = 0u; i < count_; ++i) {
			queue_.extract([] { return 1uLL; }, 1uLL);
		}
	}
}
