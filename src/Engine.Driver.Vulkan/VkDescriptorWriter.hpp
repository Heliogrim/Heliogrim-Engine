#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::driver::vk {
	/**
	 * @details Collects descriptor writes on raw handles and applies them with a single vkUpdateDescriptorSets.
	 */
	class VkDescriptorWriter {
	public:
		using this_type = VkDescriptorWriter;

	private:
		struct Entry {
			VkDescriptorSet set;
			u32 binding;
			::vk::DescriptorType type;
			bool isBuffer;
			VkImageView view;
			VkSampler sampler;
			::vk::ImageLayout layout;
			VkBuffer buffer;
			u64 offset;
			u64 range;
			/* descriptors this write covers; 0 marks a continuation element of the preceding array write */
			u32 count = 1uL;
		};

	private:
		Vector<Entry> _entries;

		/* Retained across flushes; cleared at the end of flush, so no pointer into them outlives it. */
		Vector<::vk::DescriptorImageInfo> _images;
		Vector<::vk::DescriptorBufferInfo> _buffers;
		Vector<::vk::WriteDescriptorSet> _writes;

	public:
		void image(
			const VkDescriptorSet set_,
			const u32 binding_,
			const VkImageView view_,
			const ::vk::ImageLayout layout_,
			const ::vk::DescriptorType type_
		);

		/** One write of `views_.size()` consecutive elements from array element 0. */
		void images(
			const VkDescriptorSet set_,
			const u32 binding_,
			const std::span<const u64> views_,
			const ::vk::ImageLayout layout_,
			const ::vk::DescriptorType type_
		);

		/** Writes the one sampler into `count_` consecutive array elements. */
		void sampler(const VkDescriptorSet set_, const u32 binding_, const VkSampler sampler_, const u32 count_ = 1uL);

		void buffer(
			const VkDescriptorSet set_,
			const u32 binding_,
			const VkBuffer buffer_,
			const u64 offset_,
			const u64 range_,
			const ::vk::DescriptorType type_
		);

		void flush(ref<const ::vk::Device> device_);

		/** Drops staged entries and scratch, keeping capacity; for a writer that may hold leftovers of an abandoned flush. */
		void discard() noexcept;

	public:
		/** Sum of the four scratch capacities; for tests. */
		[[nodiscard]] size_t capacityFingerprint() const noexcept;
	};
}
