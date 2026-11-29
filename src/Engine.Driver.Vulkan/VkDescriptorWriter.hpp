#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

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
		};

	private:
		Vector<Entry> _entries;

	public:
		void image(
			const VkDescriptorSet set_,
			const u32 binding_,
			const VkImageView view_,
			const ::vk::ImageLayout layout_,
			const ::vk::DescriptorType type_
		);

		void sampler(const VkDescriptorSet set_, const u32 binding_, const VkSampler sampler_);

		void buffer(
			const VkDescriptorSet set_,
			const u32 binding_,
			const VkBuffer buffer_,
			const u64 offset_,
			const u64 range_,
			const ::vk::DescriptorType type_
		);

		void flush(ref<const ::vk::Device> device_);
	};
}
