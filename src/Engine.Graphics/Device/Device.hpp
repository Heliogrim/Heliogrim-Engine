#pragma once

#include <cstdint>

#include "../API/__vkFwd.hpp"
#include "../Application/Application.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

namespace hg::engine::graphics {
	/**
	 * Forward Declaration CommandQueue.
	 */
	class CommandQueue;

	/**
	 * Forward Declaration Surface.
	 */
	class Surface;

	class Device final :
		public std::enable_shared_from_this<Device> {
	public:
		explicit Device(cref<Application> application_, ptr<Surface> surface_ = nullptr) noexcept;

		~Device();

		void setup();

		void destroy();

		[[nodiscard]] vk::Device vkDevice() const noexcept;

		[[nodiscard]] cref<Application> application() const noexcept;

		[[nodiscard]] vk::PhysicalDevice vkPhysicalDevice() const noexcept;

		/**
		 * Largest size a single vk::Buffer may have (Vulkan 1.3 maxBufferSize), read once during setup.
		 */
		[[nodiscard]] u64 maxBufferSize() const noexcept;

		/** Cached once at setup. */
		[[nodiscard]] ref<const vk::PhysicalDeviceLimits> limits() const noexcept;

	private:
		uptr<memory::GlobalPooledAllocator> _alloc;

	public:
		[[nodiscard]] nmpt<memory::GlobalPooledAllocator> allocator() const noexcept;

	private:
		ptr<CommandQueue> _computeQueue;

	public:
		ptr<CommandQueue> computeQueue() const noexcept;

	private:
		ptr<CommandQueue> _graphicsQueue;

	public:
		ptr<CommandQueue> graphicsQueue() const noexcept;

	private:
		ptr<CommandQueue> _transferQueue;

	public:
		ptr<CommandQueue> transferQueue() const noexcept;

	public:
		/**
		 * Lazily creates and caches the sampler for a desc; the handle lives until device teardown.
		 */
		[[nodiscard]] VkSampler sampler(ref<const SamplerDesc> desc_);

	private:
		concurrent::SpinMutex _samplerMtx;
		DenseMap<SamplerDesc, VkSampler, std::hash<SamplerDesc>> _samplers;

		nmpt<const Application> _application;
		ptr<Surface> _surface;

		VkDevice _device = nullptr;
		VkPhysicalDevice _physicalDevice = nullptr;
		u64 _maxBufferSize = 0uLL;
		/* heap-held: Device.hpp only sees forward declarations of vk:: structs */
		uptr<vk::PhysicalDeviceLimits> _limits;

		uint32_t getQueueFamilyIdx(const vk::QueueFlagBits& flag_) const;
	};
}
