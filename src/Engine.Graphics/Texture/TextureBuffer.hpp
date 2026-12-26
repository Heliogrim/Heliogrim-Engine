#pragma once

#include "../API/VkFlagStore.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	class TextureBuffer final {
	public:
		/**
		 * Default constructor
		 */
		TextureBuffer();

		/**
		 * Destructor
		 */
		~TextureBuffer() noexcept;

		/**
		 * Cast that converts the given to a bool
		 *
		 * @returns The result of the operation.
		 */
		explicit operator bool() const noexcept;

		/**
		 * Destroys this
		 */
		void destroy();

	private:
		/**
		 * Device
		 */
		VkDevice _vkDevice = nullptr;

	public:
		/**
		 * Gets the device
		 *
		 * @returns A reference to the VkDevice.
		 */
		[[nodiscard]] ref<VkDevice> vkDevice() noexcept;

	private:
		/**
		 * Image
		 */
		VkImage _image = nullptr;

	public:
		/**
		 * Gets the image
		 *
		 * @returns A vk::Image.
		 */
		[[nodiscard]] vk::Image image() const noexcept;

		/**
		 * Gets the image
		 *
		 * @returns A reference to the VkImage.
		 */
		[[nodiscard]] ref<VkImage> image() noexcept;

	private:
		/**
		 * Memory
		 */
		VkDeviceMemory _memory = nullptr;

	public:
		/**
		 * Gets the memory
		 *
		 * @returns A vk::DeviceMemory.
		 */
		[[nodiscard]] vk::DeviceMemory memory() const noexcept;

		/**
		 * Gets the memory
		 *
		 * @returns A reference to the VkDeviceMemory.
		 */
		[[nodiscard]] ref<VkDeviceMemory> memory() noexcept;

	private:
		/**
		 * Memory Size
		 */
		u64 _memorySize;

	public:
		/**
		 * Memory size
		 *
		 * @returns An u64.
		 */
		[[nodiscard]] u64 memorySize() const noexcept;

		/**
		 * Memory size
		 *
		 * @returns A reference to an u64.
		 */
		[[nodiscard]] u64& memorySize() noexcept;

	private:
		/**
		 * Memory Align
		 */
		u64 _memoryAlign;

	public:
		/**
		 * Memory align
		 *
		 * @returns An u64.
		 */
		[[nodiscard]] u64 memoryAlign() const noexcept;

		/**
		 * Memory align
		 *
		 * @returns A reference to an u64.
		 */
		[[nodiscard]] u64& memoryAlign() noexcept;

	private:
		/**
		 * Memory Mapped
		 */
		void* _memoryMapped;

	public:
		/**
		 * Memory mapped
		 *
		 * @returns Null if it fails, else a pointer to a void.
		 */
		[[nodiscard]] void* memoryMapped() const noexcept;

		[[nodiscard]] void*& memoryMapped() noexcept;

	private:
		/**
		 * Sharing Mode
		 */
		vk::SharingMode _sharing;

	public:
		/**
		 * Sharing mode
		 *
		 * @returns A vk::SharingMode.
		 */
		[[nodiscard]] vk::SharingMode sharingMode() const noexcept;

		/**
		 * Sharing mode
		 *
		 * @returns A reference to a vk::SharingMode.
		 */
		[[nodiscard]] vk::SharingMode& sharingMode() noexcept;

	private:
		/**
		 * Tiling
		 */
		vk::ImageTiling _tiling;

	public:
		/**
		 * Gets the tiling
		 *
		 * @returns A vk::ImageTiling.
		 */
		[[nodiscard]] vk::ImageTiling tiling() const noexcept;

		/**
		 * Gets the tiling
		 *
		 * @returns A reference to a vk::ImageTiling.
		 */
		[[nodiscard]] vk::ImageTiling& tiling() noexcept;

	private:
		/**
		 * Vulkan API
		 */
	public:
		VkFlagStore<vk::ImageAspectFlagBits> _vkAspect {};
		VkFlagStore<vk::ImageCreateFlagBits> _vkCreate {};
		vk::ImageLayout _vkLayout;
		VkFlagStore<vk::ImageUsageFlagBits> _vkUsage {};
	};
}
