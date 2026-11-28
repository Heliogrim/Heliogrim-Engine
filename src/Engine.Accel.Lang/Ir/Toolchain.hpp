#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel::lang::ir {
	/** Bump when the emitter, layout pass, Build-tier recipe or any enum written into a key changes. */
	constexpr u32 accelToolchainVersion = 1uL;
}
