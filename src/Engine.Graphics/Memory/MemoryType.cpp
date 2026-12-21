#include "MemoryType.hpp"

import std;

using namespace hg::engine::graphics;
using namespace hg;

Opt<u32> engine::graphics::find_memory_type(
	ref<const vk::PhysicalDevice> device_,
	const uint32_t types_,
	ref<const vk::MemoryPropertyFlags> flags_
) {
	const vk::PhysicalDeviceMemoryProperties memProps = device_.getMemoryProperties();

	for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
		if ((types_ & (1 << i)) && (memProps.memoryTypes[i].propertyFlags & flags_) == flags_)
			return i;
	}

	return None;
}

uint32_t engine::graphics::get_memory_type(
	ref<const vk::PhysicalDevice> device_,
	const uint32_t types_,
	ref<const vk::MemoryPropertyFlags> flags_
) {
	if (const auto found = find_memory_type(device_, types_, flags_)) {
		return *found;
	}

	throw std::runtime_error("Failed to find suitable memory type.");
}
