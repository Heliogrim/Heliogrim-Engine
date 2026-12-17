#pragma once

#include "RetireQueue.hpp"
#include "VkNativeQueue.hpp"
#include "VkTimeline.hpp"
#include "../API/__vkFwd.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * Forward Declaration CommandPool.
	 */
	class CommandPool;

	/**
	 * Forward Declaration CommandBuffer.
	 */
	class CommandBuffer;

	/**
	 * Forward Declaration CommandBatch.
	 */
	class CommandBatch;

	class CommandQueue final :
		public driver::vk::VkNativeQueue {
	public:
		using value_type = CommandQueue;
		using reference_type = CommandQueue&;
		using const_reference_type = const CommandQueue&;

		CommandQueue(cref<sptr<Device>> device_, const u32 idx_, const u32 familyIdx_);

		~CommandQueue() = default;

		void setup();

		void destroy();

		explicit operator bool() const;

		void submit(const CommandBatch& batch_, VkFence fence_ = nullptr);

		void submitWait(const CommandBuffer& buffer_);

	private:
		sptr<Device> _device;
		concurrent::SpinMutex _submitMutex;
		uptr<driver::vk::VkTimeline> _timeline;
		Arc<RetireQueue> _retire = make_smr<RetireQueue>();

	public:
		[[nodiscard]] const sptr<Device>& device() const noexcept;

		/**
		 * Serialises every vkQueueSubmit/vkQueueWaitIdle on this queue; Vulkan needs external synchronisation, and several renderers share it.
		 */
		[[nodiscard]] ref<concurrent::SpinMutex> submitMutex() noexcept;

		/**
		 * The frame timeline; only the graphics queue owns one (valid between setup and destroy).
		 */
		[[nodiscard]] ref<driver::vk::VkTimeline> timeline() noexcept;

		/**
		 * The retire queue; shared, because resources may hold it past the queue (Q-7).
		 * Only the graphics queue's sink is extracted.
		 */
		[[nodiscard]] Arc<RetireQueue> retire() const noexcept;

		/**
		 * Tick thread, start of a tick: publishes staged values, stamps and runs retired entries whose timeline value completed.
		 */
		void extract();

	private:
		u32 _idx = ~0uL;
		u32 _familyIdx = ~0uL;

		VkQueue _vkQueue = nullptr;

	public:
		[[nodiscard]] u32 familyIdx() const noexcept;

		[[nodiscard]] vk::Queue vkQueue() const noexcept;

	private:
		ptr<CommandPool> _pool;

	public:
		[[nodiscard]] ptr<CommandPool> pool() const noexcept;
	};
}
