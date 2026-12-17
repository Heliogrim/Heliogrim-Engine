#pragma once

#include "../API/__vkFwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	class TextureBuffer final {
	public:
		TextureBuffer();

		~TextureBuffer() noexcept;

		explicit operator bool() const noexcept;

		void destroy();

	private:
		VkDevice _vkDevice = nullptr;

	public:
		[[nodiscard]] ref<VkDevice> vkDevice() noexcept;

	private:
		VkImage _image = nullptr;

	public:
		[[nodiscard]] vk::Image image() const noexcept;

		[[nodiscard]] ref<VkImage> image() noexcept;

	private:
		VkDeviceMemory _memory = nullptr;

	public:
		[[nodiscard]] vk::DeviceMemory memory() const noexcept;

		[[nodiscard]] ref<VkDeviceMemory> memory() noexcept;

	private:
		u64 _memorySize;

	public:
		[[nodiscard]] u64 memorySize() const noexcept;

		[[nodiscard]] u64& memorySize() noexcept;

	private:
		u64 _memoryAlign;

	public:
		[[nodiscard]] u64 memoryAlign() const noexcept;

		[[nodiscard]] u64& memoryAlign() noexcept;

	private:
		void* _memoryMapped;

	public:
		[[nodiscard]] void* memoryMapped() const noexcept;

		[[nodiscard]] void*& memoryMapped() noexcept;

	private:
		vk::SharingMode _sharing;

	public:
		[[nodiscard]] vk::SharingMode sharingMode() const noexcept;

		/**
		 * Sharing mode
		 *
		 * @returns A reference to a vk::SharingMode.
		 */
		[[nodiscard]] vk::SharingMode& sharingMode() noexcept;

	private:
		vk::ImageTiling _tiling;

	public:
		[[nodiscard]] vk::ImageTiling tiling() const noexcept;

		[[nodiscard]] vk::ImageTiling& tiling() noexcept;

	private:
	public:
		VkFlagStore<vk::ImageAspectFlagBits> _vkAspect {};
		VkFlagStore<vk::ImageCreateFlagBits> _vkCreate {};
		vk::ImageLayout _vkLayout;
		VkFlagStore<vk::ImageUsageFlagBits> _vkUsage {};
	};
}
