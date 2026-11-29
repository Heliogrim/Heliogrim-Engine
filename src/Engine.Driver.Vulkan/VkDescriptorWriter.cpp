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

void VkDescriptorWriter::sampler(const VkDescriptorSet set_, const u32 binding_, const VkSampler sampler_) {
	_entries.push_back(
		Entry {
			set_, binding_, ::vk::DescriptorType::eSampler, false, nullptr, sampler_, ::vk::ImageLayout::eUndefined,
			nullptr, 0uLL, 0uLL
		}
	);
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
	auto images = Vector<::vk::DescriptorImageInfo> {};
	auto buffers = Vector<::vk::DescriptorBufferInfo> {};
	for (const auto& entry : _entries) {
		if (entry.isBuffer) {
			buffers.emplace_back(entry.buffer, entry.offset, entry.range);

		} else {
			images.emplace_back(entry.sampler, entry.view, entry.layout);
		}
	}

	auto writes = Vector<::vk::WriteDescriptorSet> {};
	auto imageIdx = 0uz;
	auto bufferIdx = 0uz;
	for (const auto& entry : _entries) {
		auto write = ::vk::WriteDescriptorSet { entry.set, entry.binding, 0uL, 1uL, entry.type };
		if (entry.isBuffer) {
			write.pBufferInfo = &buffers[bufferIdx++];

		} else {
			write.pImageInfo = &images[imageIdx++];
		}

		writes.push_back(write);
	}

	device_.updateDescriptorSets(static_cast<u32>(writes.size()), writes.data(), 0uL, nullptr);
	_entries.clear();
}
