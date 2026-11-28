#pragma once

#include "GraphicsPassSpecification.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/**
	 * @details Fills the Vulkan backend's input from the engine-typed state; always sets `rendering` and leaves `pass` empty.
	 */
	[[nodiscard]] GraphicsPassSpecification toVkSpecification(ref<const FixedState> state_);
}
