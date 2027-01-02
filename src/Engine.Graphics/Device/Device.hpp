#pragma once

#include <stdint.h>

#include "../API/__vkFwd.hpp"
#include "../Application/Application.hpp"
#include "../Memory/GlobalPooledAllocator.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.Types;
#endif

namespace hg::engine::graphics {
	/**
	 * Forward Declaration BindlessSet.
	 *
	 * @author Julius
	 * @date 23.12.2026
	 */
	class BindlessSet;

	/**
	 * Forward Declaration CommandQueue.
	 *
	 * @author Julius
	 * @date 11.12.2020
	 */
	class CommandQueue;

	/**
	 * Forward Declaration Surface.
	 *
	 * @author Julius
	 * @date 11.12.2020
	 */
	class Surface;

	/** The message naming the first feature or limit the engine requires and the GPU lacks, or none. */
	[[nodiscard]] Opt<String> checkDeviceRequirements(
		ref<const vk::PhysicalDeviceFeatures> core_,
		ref<const vk::PhysicalDeviceVulkan12Features> v12_,
		ref<const vk::PhysicalDeviceLimits> limits_
	);

	/** The subgroup operations a compute stage may use; the basic ones are guaranteed by Vulkan. */
	struct SubgroupSupport {
		bool compute = false;
		bool vote = false;
		bool ballot = false;
		bool arithmetic = false;
		bool maximalReconvergence = false;
	};

	/** The support the properties report; reconvergence is a feature and stays false. */
	[[nodiscard]] SubgroupSupport subgroupSupportOf(ref<const vk::PhysicalDeviceVulkan11Properties> v11_) noexcept;

	class Device final :
		public std::enable_shared_from_this<Device> {
	public:
		/**
		 * Constructor
		 *
		 * @author Julius
		 * @date 17.11.2020
		 *
		 * @param  application_ The application.
		 * @param  surface_ The surface.
		 */
		explicit Device(cref<Application> application_, ptr<Surface> surface_ = nullptr) noexcept;

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 09.11.2020
		 */
		~Device();

		/**
		 * Setups this
		 *
		 * @author Julius
		 * @date 09.11.2020
		 */
		void setup();

		/**
		 * Destroys this
		 *
		 * @author Julius
		 * @date 09.11.2020
		 */
		void destroy();

		/**
		 * Gets the vk device
		 *
		 * @author Julius
		 * @date 09.11.2020
		 *
		 * @returns The vk::Device.
		 */
		[[nodiscard]] vk::Device vkDevice() const noexcept;

		[[nodiscard]] cref<Application> application() const noexcept;

		/**
		 * Gets the vk physical device
		 *
		 * @author Julius
		 * @date 09.11.2020
		 *
		 * @returns The vk::PhysicalDevice.
		 */
		[[nodiscard]] vk::PhysicalDevice vkPhysicalDevice() const noexcept;

		/**
		 * Largest size a single vk::Buffer may have (Vulkan 1.3 maxBufferSize), read once during setup.
		 */
		[[nodiscard]] u64 maxBufferSize() const noexcept;

		/** Cached once at setup. */
		[[nodiscard]] ref<const vk::PhysicalDeviceLimits> limits() const noexcept;

		/** Cached once at setup. */
		[[nodiscard]] ref<const SubgroupSupport> subgroupSupport() const noexcept;

	private:
		uptr<memory::GlobalPooledAllocator> _alloc;

	public:
		[[nodiscard]] nmpt<memory::GlobalPooledAllocator> allocator() const noexcept;

	private:
		/**
		 * Compute Queue
		 */
		ptr<CommandQueue> _computeQueue;

	public:
		/**
		 * Calculates the queue
		 *
		 * @author Julius
		 * @date 08.12.2020
		 *
		 * @returns The calculated queue.
		 */
		ptr<CommandQueue> computeQueue() const noexcept;

	private:
		/**
		 * Graphics Queue
		 */
		ptr<CommandQueue> _graphicsQueue;

	public:
		/**
		 * Graphics queue
		 *
		 * @author Julius
		 * @date 08.12.2020
		 *
		 * @returns A ptr&lt;CommandQueue&gt;
		 */
		ptr<CommandQueue> graphicsQueue() const noexcept;

	private:
		/**
		 * Transfer Queue
		 */
		ptr<CommandQueue> _transferQueue;

	public:
		/**
		 * Transfer queue
		 *
		 * @author Julius
		 * @date 08.12.2020
		 *
		 * @returns A ptr&lt;CommandQueue&gt;
		 */
		ptr<CommandQueue> transferQueue() const noexcept;

	public:
		/**
		 * Lazily creates and caches the sampler for a desc; the handle lives until device teardown.
		 */
		[[nodiscard]] VkSampler sampler(ref<const SamplerDesc> desc_);

	private:
		concurrent::SpinMutex _samplerMtx;
		DenseMap<SamplerDesc, VkSampler, std::hash<SamplerDesc>> _samplers;

	private:
		void destroySamplers() noexcept;

	private:
		uptr<BindlessSet> _bindless;

	public:
		/** Created in setup with the default capacity clamped to the device limits; lives until destroy. */
		[[nodiscard]] ref<BindlessSet> bindless() const noexcept;

	private:
		nmpt<const Application> _application;
		ptr<Surface> _surface;

		VkDevice _device = nullptr;
		VkPhysicalDevice _physicalDevice = nullptr;
		u64 _maxBufferSize = 0uLL;
		/* heap-held: Device.hpp only sees forward declarations of vk:: structs */
		uptr<vk::PhysicalDeviceLimits> _limits;
		SubgroupSupport _subgroupSupport {};

	private:
		/**
		 * Gets queue family index
		 *
		 * @author Julius
		 * @date 09.11.2020
		 *
		 * @param  flag_ The flag.
		 *
		 * @returns The queue family index.
		 */
		uint32_t getQueueFamilyIdx(const vk::QueueFlagBits& flag_) const;
	};
}
