#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * One command pool per frame slot per recording worker thread (a pool is not thread safe, a worker owns its pools).
	 * A slot's pools are reset only once its timeline value is reached; never earlier, never by polling.
	 */
	class CommandPools {
	public:
		using this_type = CommandPools;

	public:
		explicit CommandPools(sptr<graphics::Device> device_);

		CommandPools(ref<const this_type>) = delete;

		/** Requires an idle device and no live command buffers from these pools. */
		~CommandPools();

	private:
		struct KeyHash {
			[[nodiscard]] std::size_t operator()(const std::pair<u32, u64>& key_) const noexcept {
				auto seed = static_cast<std::size_t>(key_.second);
				hash::hash_combine(seed, static_cast<std::size_t>(key_.first));
				return seed;
			}
		};

	private:
		sptr<graphics::Device> _device;
		concurrent::SpinMutex _lock;
		DenseMap<std::pair<u32, u64>, uptr<graphics::CommandPool>, KeyHash> _pools;
		std::atomic<u64> _resets { 0uLL };

	public:
		/**
		 * The pool of the calling worker for `slot_`, created on first use. Valid until the pools are destroyed.
		 * Keyed by OS thread index: acquire after the caller's last yield; recording must not park until the buffer is ended.
		 */
		[[nodiscard]] ref<graphics::CommandPool> acquire(const u32 slot_);

		/** Waits for `value_` on the timeline, then resets every pool of `slot_`. `value_ == 0` (slot never used) resets at once. */
		void reset(const u32 slot_, ref<driver::vk::VkTimeline> timeline_, const u64 value_);

		/** Completed pool resets; for tests. */
		[[nodiscard]] u64 resets() const noexcept;
	};
}
