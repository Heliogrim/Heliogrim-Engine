#include "VkSubmit2.hpp"

#include <Engine.Graphics/vkinc.hpp>

import std;

using namespace hg;

void driver::vk::submit2(
	ref<const ::vk::Queue> queue_,
	std::span<const ::vk::CommandBufferSubmitInfo> commandBuffers_,
	std::span<const ::vk::SemaphoreSubmitInfo> waits_,
	std::span<const ::vk::SemaphoreSubmitInfo> signals_
) {
	const auto info = ::vk::SubmitInfo2 {
		{},
		static_cast<u32>(waits_.size()), waits_.data(),
		static_cast<u32>(commandBuffers_.size()), commandBuffers_.data(),
		static_cast<u32>(signals_.size()), signals_.data()
	};
	// Throws on failure, like every other submission through vulkan-hpp
	queue_.submit2(info);
}
