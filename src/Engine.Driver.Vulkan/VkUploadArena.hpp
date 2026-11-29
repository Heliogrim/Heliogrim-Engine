#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::driver::vk {
	struct VkUploadSlice {
		VkBuffer buffer;
		u64 offset;
		u64 size;
		ptr<void> mapped;
	};

	/**
	 * @details Bump allocator over persistently mapped, host visible and coherent buffer chunks (64 KiB each,
	 *	or one larger chunk for a bigger request). `reset()` rewinds and keeps the chunks.
	 */
	class VkUploadArena {
	public:
		using this_type = VkUploadArena;

	public:
		VkUploadArena(ref<const ::vk::PhysicalDevice> physical_, ref<const ::vk::Device> device_);

		VkUploadArena(ref<const this_type>) = delete;

		VkUploadArena(mref<this_type> other_) noexcept;

		~VkUploadArena();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type> other_) noexcept;

	private:
		struct Chunk {
			VkBuffer buffer;
			VkDeviceMemory memory;
			ptr<std::byte> mapped;
			u64 size;
			u64 used;
		};

	private:
		VkDevice _device;
		VkPhysicalDevice _physical;
		u64 _minAlignment;
		Vector<Chunk> _chunks;
		std::size_t _current = 0uz;

	private:
		void destroy() noexcept;

		void addChunk(const u64 size_);

	public:
		[[nodiscard]] u64 minAlignment() const noexcept { return _minAlignment; }

		[[nodiscard]] VkUploadSlice allocate(const u64 size_, const u64 alignment_);

		void reset() noexcept;
	};
}
