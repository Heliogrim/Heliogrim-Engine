#include "VkUploadArena.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import std;

using namespace hg::driver::vk;
using namespace hg;

namespace {
	inline constexpr auto chunkSize = 64uLL * 1024uLL;
}

VkUploadArena::VkUploadArena(ref<const ::vk::PhysicalDevice> physical_, ref<const ::vk::Device> device_) :
	_device(device_),
	_physical(physical_),
	// A slice binds as uniform or storage buffer, so it meets both offset alignments.
	_minAlignment(
		std::max(
			physical_.getProperties().limits.minUniformBufferOffsetAlignment,
			physical_.getProperties().limits.minStorageBufferOffsetAlignment
		)
	) {}

VkUploadArena::VkUploadArena(mref<this_type> other_) noexcept :
	_device(std::exchange(other_._device, nullptr)),
	_physical(other_._physical),
	_minAlignment(other_._minAlignment),
	_chunks(std::move(other_._chunks)),
	_current(std::exchange(other_._current, 0uz)) {
	other_._chunks.clear();
}

VkUploadArena::~VkUploadArena() {
	destroy();
}

ref<VkUploadArena> VkUploadArena::operator=(mref<this_type> other_) noexcept {
	if (this != std::addressof(other_)) {
		destroy();
		_device = std::exchange(other_._device, nullptr);
		_physical = other_._physical;
		_minAlignment = other_._minAlignment;
		_chunks = std::move(other_._chunks);
		other_._chunks.clear();
		_current = std::exchange(other_._current, 0uz);
	}

	return *this;
}

void VkUploadArena::destroy() noexcept {
	const auto device = ::vk::Device { _device };
	for (const auto& chunk : _chunks) {
		device.destroyBuffer(chunk.buffer);
		device.unmapMemory(chunk.memory);
		device.freeMemory(chunk.memory);
	}

	_chunks.clear();
}

// shortcut: one vkAllocateMemory per 64 KiB chunk, switch to Device::allocator() when chunk count grows
void VkUploadArena::addChunk(const u64 size_) {
	const auto device = ::vk::Device { _device };
	const auto memoryProps = ::vk::PhysicalDevice { _physical }.getMemoryProperties();
	constexpr auto usage = ::vk::BufferUsageFlagBits::eUniformBuffer |
		::vk::BufferUsageFlagBits::eStorageBuffer |
		::vk::BufferUsageFlagBits::eTransferSrc;
	const auto buffer = device.createBuffer({ {}, size_, usage, ::vk::SharingMode::eExclusive });
	const auto req = device.getBufferMemoryRequirements(buffer);

	constexpr auto wanted = ::vk::MemoryPropertyFlagBits::eHostVisible | ::vk::MemoryPropertyFlagBits::eHostCoherent;
	auto type = memoryProps.memoryTypeCount;
	for (auto i = 0uL; i < memoryProps.memoryTypeCount; ++i) {
		if ((req.memoryTypeBits & (1uL << i)) && (memoryProps.memoryTypes[i].propertyFlags & wanted) == wanted) {
			type = i;
			break;
		}
	}

	if (type == memoryProps.memoryTypeCount) {
		device.destroyBuffer(buffer);
		throw std::runtime_error("no host visible coherent memory type for the upload arena");
	}

	auto memory = ::vk::DeviceMemory {};
	try {
		memory = device.allocateMemory({ req.size, type });
		device.bindBufferMemory(buffer, memory, 0uLL);
		const auto mapped = static_cast<ptr<std::byte>>(device.mapMemory(memory, 0uLL, ::vk::WholeSize));
		_chunks.push_back(Chunk { buffer, memory, mapped, size_, 0uLL });
	} catch (...) {
		device.destroyBuffer(buffer);

		if (memory) {
			device.freeMemory(memory);
		}

		throw;
	}
}

VkUploadSlice VkUploadArena::allocate(const u64 size_, const u64 alignment_) {
	assert(size_ > 0uLL);
	const auto align = std::max({ alignment_, _minAlignment, 1uLL });
	assert(std::has_single_bit(align));

	for (; _current < _chunks.size(); ++_current) {
		auto& chunk = _chunks[_current];
		const auto offset = (chunk.used + align - 1uLL) & ~(align - 1uLL);
		if (offset + size_ <= chunk.size) {
			chunk.used = offset + size_;
			return { chunk.buffer, offset, size_, chunk.mapped + offset };
		}
	}

	addChunk(std::max(chunkSize, size_));
	_current = _chunks.size() - 1uz;
	auto& chunk = _chunks.back();
	chunk.used = size_;
	return { chunk.buffer, 0uLL, size_, chunk.mapped };
}

void VkUploadArena::reset() noexcept {
	for (auto& chunk : _chunks) {
		chunk.used = 0uLL;
	}

	_current = 0uz;
}
