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
		CommandPool(const ptr<CommandQueue>& queue_) noexcept;

		~CommandPool() noexcept = default;

		void setup();

		void destroy();

		[[nodiscard]] CommandBuffer make();

		[[nodiscard]] CommandBuffer make(bool secondary_);

		void release(const CommandBuffer& buffer_);

		/** Recycles every buffer of the pool; none may still be executing. */
		void reset();

	private:
		ptr<CommandQueue> _queue;

	public:
		[[nodiscard]] ptr<CommandQueue> queue() noexcept;

	private:
		mutable hg::concurrent::FiberMutex _lck;

	public:
		[[nodiscard]] ref<hg::concurrent::FiberMutex> lck() const;

	private:
		VkCommandPool _vkPool = nullptr;
	};
}
