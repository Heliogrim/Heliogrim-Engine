#include "VkDescriptorWriter.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import std;

using namespace hg::driver::vk;
using namespace hg;

void VkDescriptorWriter::image(
	const VkDescriptorSet set_,
	const u32 binding_,
	const VkImageView view_,
	const ::vk::ImageLayout layout_,
	const ::vk::DescriptorType type_
) {
	// A combined image sampler needs its sampler; write it through sampler() plus image() on separate types instead.
	assert(type_ != ::vk::DescriptorType::eCombinedImageSampler);
	_entries.push_back(Entry { set_, binding_, type_, false, view_, nullptr, layout_, nullptr, 0uLL, 0uLL });
}

void VkDescriptorWriter::images(
	const VkDescriptorSet set_,
	const u32 binding_,
	const std::span<const u64> views_,
	const ::vk::ImageLayout layout_,
	const ::vk::DescriptorType type_
) {
	assert(type_ != ::vk::DescriptorType::eCombinedImageSampler);
	auto count = static_cast<u32>(views_.size());
	for (const auto view : views_) {
		_entries.push_back(Entry { set_, binding_, type_, false, reinterpret_cast<VkImageView>(view), nullptr, layout_, nullptr, 0uLL, 0uLL, count });
		count = 0uL;
	}
}

void VkDescriptorWriter::sampler(const VkDescriptorSet set_, const u32 binding_, const VkSampler sampler_, const u32 count_) {
	for (auto i = 0uL; i < count_; ++i) {
		_entries.push_back(
			Entry {
				set_, binding_, ::vk::DescriptorType::eSampler, false, nullptr, sampler_, ::vk::ImageLayout::eUndefined,
				nullptr, 0uLL, 0uLL, i == 0uL ? count_ : 0uL
			}
		);
	}
}

void VkDescriptorWriter::buffer(
	const VkDescriptorSet set_,
	const u32 binding_,
	const VkBuffer buffer_,
	const u64 offset_,
	const u64 range_,
	const ::vk::DescriptorType type_
) {
	_entries.push_back(
		Entry { set_, binding_, type_, true, nullptr, nullptr, ::vk::ImageLayout::eUndefined, buffer_, offset_, range_ }
	);
}

void VkDescriptorWriter::flush(ref<const ::vk::Device> device_) {
	if (_entries.empty()) {
		return;
	}

	// Contiguous storage: Vulkan reads the writes as one array, and infos are filled before any write points into them.
	for (const auto& entry : _entries) {
		if (entry.isBuffer) {
			_buffers.emplace_back(entry.buffer, entry.offset, entry.range);

		} else {
			_images.emplace_back(entry.sampler, entry.view, entry.layout);
		}
	}

	auto imageIdx = 0uz;
	auto bufferIdx = 0uz;
	for (const auto& entry : _entries) {
		if (entry.count == 0uL) {
			continue;
		}

		auto write = ::vk::WriteDescriptorSet { entry.set, entry.binding, 0uL, entry.count, entry.type };
		if (entry.isBuffer) {
			write.pBufferInfo = &_buffers[bufferIdx++];

		} else {
			write.pImageInfo = &_images[imageIdx];
			imageIdx += entry.count;
		}

		_writes.push_back(write);
	}

	device_.updateDescriptorSets(static_cast<u32>(_writes.size()), _writes.data(), 0uL, nullptr);

	discard();
}

void VkDescriptorWriter::discard() noexcept {
	_entries.clear();
	_images.clear();
	_buffers.clear();
	_writes.clear();
}

size_t VkDescriptorWriter::capacityFingerprint() const noexcept {
	return _entries.capacity() + _images.capacity() + _buffers.capacity() + _writes.capacity();
}
