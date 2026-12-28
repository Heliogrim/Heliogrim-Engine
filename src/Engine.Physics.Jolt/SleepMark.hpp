#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	/** What the next drain knows about a body index; `eListed` is a listed index whose sleeping body was destroyed. */
	enum class SleepMark : u8 {
		eNone,
		eListed,
		eAsleep
	};
}
