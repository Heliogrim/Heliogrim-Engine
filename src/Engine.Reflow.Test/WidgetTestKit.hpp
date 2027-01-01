#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}
}
