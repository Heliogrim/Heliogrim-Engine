#include "HostBuffer.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

HostBuffer::HostBuffer(ref<const sptr<Device>> device_, const u64 size_, const VkBufferUsageFlags usage_) :
	_dedicated(device_) {

	const auto usage = vk::BufferUsageFlags { usage_ };
	buffer.device = device_->vkDevice();
	buffer.size = size_;
	buffer.usageFlags = usage;
	buffer.buffer = device_->vkDevice().createBuffer({ {}, size_, usage, vk::SharingMode::eExclusive });

	const auto requirements = device_->vkDevice().getBufferMemoryRequirements(buffer.buffer);
	const auto result = _dedicated.allocate(
		memory::MemoryLayout {
			requirements.alignment,
			MemoryProperty::eHostVisible | MemoryProperty::eHostCoherent,
			requirements.memoryTypeBits
		},
		requirements.size,
		buffer.memory
	);
	if (result != memory::AllocationResult::eSuccess) {
		buffer.destroy();
		throw std::runtime_error("host buffer allocation failed");
	}

	buffer.bind();
	buffer.map(size_);
}

HostBuffer::~HostBuffer() {
	if (buffer.memory && buffer.memory->mapping) {
		buffer.unmap();
	}

	buffer.destroy();
}

std::span<u32> HostBuffer::words() const {
	return { static_cast<ptr<u32>>(buffer.memory->mapping), static_cast<size_t>(buffer.size / sizeof(u32)) };
}
