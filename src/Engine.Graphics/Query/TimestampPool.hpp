#pragma once

#include "../API/__vkFwd.hpp"
#include "../Device/Device.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * Timestamp query pool.
	 *
	 * For now timestamps are recorded on the graphics queue family only: the valid bits are that family's (OC-W2).
	 * Dev-only by use: compiled into every build, no production render path records timestamps (OC-W3).
	 * W26.4's adapter reuses this pool and the two render commands.
	 * Recorded commands hold the raw query pool: it must outlive the timeline value of every frame that records into it.
	 */
	class TimestampPool {
	public:
		explicit TimestampPool(ref<const sptr<Device>> device_, const u32 count_);

		TimestampPool(ref<const TimestampPool>) = delete;

		~TimestampPool();

	public:
		ref<TimestampPool> operator=(ref<const TimestampPool>) = delete;

	private:
		sptr<Device> _device;
		_::VkQueryPool _pool;
		u32 _count;
		u32 _validBits;
		f32 _period;

	public:
		[[nodiscard]] _::VkQueryPool pool() const noexcept;

		[[nodiscard]] u32 count() const noexcept;

		[[nodiscard]] u32 validBits() const noexcept;

		/** Nanoseconds per tick. */
		[[nodiscard]] f32 period() const noexcept;

		/**
		 * 64-bit results with wait; call after the frame's timeline value completed.
		 * Waits on all `count()` queries: every one must have been written since its reset.
		 */
		[[nodiscard]] Vector<u64> read() const;
	};

	/** Elapsed nanoseconds from `t0_` to `t1_`, both counters wrapping at `validBits_`. */
	[[nodiscard]] f64 timestampIntervalNs(const u64 t0_, const u64 t1_, const u32 validBits_, const f32 period_) noexcept;
}
