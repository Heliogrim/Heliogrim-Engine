#pragma once

#include "CommandQueue.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * Forward Declaration CommandBuffer.
	 */
	class CommandBuffer;

	class CommandPool final {
	public:
		/**
		 * Constructor
		 *
		 * @param  queue_ The queue.
		 */
		CommandPool(const ptr<CommandQueue>& queue_) noexcept;

		/**
		 * Destructor
		 */
		~CommandPool() noexcept = default;

		/**
		 * Setups this
		 */
		void setup();

		/**
		 * Destroys this
		 */
		void destroy();

		/**
		 * Constructs a new CommandBuffer
		 *
		 * @returns A CommandBuffer.
		 */
		[[nodiscard]] CommandBuffer make();

		[[nodiscard]] CommandBuffer make(bool secondary_);

		/**
		 * Releases the given buffer
		 *
		 * @param  buffer_ The buffer.
		 */
		void release(const CommandBuffer& buffer_);

		/** Recycles every buffer of the pool; none may still be executing. */
		void reset();

	private:
		/**
		 * Command Queue
		 */
		ptr<CommandQueue> _queue;

	public:
		/**
		 * Gets the queue
		 *
		 * @returns A ptr&lt;CommandQueue&gt;
		 */
		[[nodiscard]] ptr<CommandQueue> queue() noexcept;

	private:
		/**
		 * Synchronization Lock
		 */
		mutable hg::concurrent::FiberMutex _lck;

	public:
		/**
		 * Get a mutable reference to internal synchronization lock
		 */
		[[nodiscard]] ref<hg::concurrent::FiberMutex> lck() const;

	private:
		/**
		 * Vulkan API
		 */
		VkCommandPool _vkPool = nullptr;
	};
}
