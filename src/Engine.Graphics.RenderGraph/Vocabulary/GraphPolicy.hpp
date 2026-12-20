#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	enum class RunPolicy : u8 {
		eEveryFrame,
		eOnceUntilInvalidated,
		eOnChange,
		eWhenReadbackSlotFree
	};

	struct GraphPolicy {
		u32 blockReleaseDelayFrames = 240;
		u32 transientReleaseDelayFrames = 240;
	};
}
