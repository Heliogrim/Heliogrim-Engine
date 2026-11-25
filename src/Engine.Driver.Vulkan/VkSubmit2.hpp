#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::driver::vk {
	/**
	 * @details One `vkQueueSubmit2` without a fence; completion is observed through the signalled semaphores.
	 */
	void submit2(
		ref<const ::vk::Queue> queue_,
		std::span<const ::vk::CommandBufferSubmitInfo> commandBuffers_,
		std::span<const ::vk::SemaphoreSubmitInfo> waits_,
		std::span<const ::vk::SemaphoreSubmitInfo> signals_
	);
}
