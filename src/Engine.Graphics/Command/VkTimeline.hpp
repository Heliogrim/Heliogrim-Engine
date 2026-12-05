#pragma once

#include "../API/__vkFwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
import std;
#endif

namespace hg::driver::vk {
	/**
	 * @details One timeline semaphore whose reached values complete scheduler Signals, without a fence and
	 *	without polling. A completer thread blocks in `vkWaitSemaphores` (WAIT_ANY) on the timeline reaching the
	 *	lowest pending value and on the host-signalled `wake` semaphore; it sets every pending Signal whose value
	 *	the counter reached, then waits again. The wait times out after 1 s internally and re-evaluates, so a
	 *	failed `wake` signal (out of memory) delays the completer instead of parking it forever; callers never
	 *	wait timed. After a timeout the completer only try-locks and yields to announced callers (`_contenders`); a contended lock skips the round and
	 *	waits again on the same targets. `waitable(v)` reads the counter first: a value the GPU already reached
	 *	returns an already set Signal without parking; only an unreached value registers a Signal and wakes the
	 *	completer (the slow path, also taken when the counter read fails). Protocol model: VkTimeline.tla beside this header.
	 *
	 *	Ownership: Signals are shared. The timeline's map holds one per registered value and `waitable` hands out
	 *	a share; waiters on the same value share it. A value already reached, or any value after shutdown(), yields
	 *	an always-set Signal. The first `waitable(w)` with `w >= value + retainValues` only drops the map's share of a
	 *	reached Signal, so a waiter keeps it alive until it releases its `sptr`. Keep the `sptr` for the whole `wait()`.
	 *	Pending Signals are set by shutdown() or an error, never freed while unset, so the timeline may be destroyed
	 *	once the waiters have returned (it no longer owns what they wait on).
	 *
	 *	Shutdown: shutdown() (also run by the destructor) stops the completer through `wake`, joins it and sets
	 *	every pending Signal, so waiters return although their value was not reached. The owner must not destroy
	 *	the timeline before those waiters have returned.
	 *
	 *	Error: if reading the counter or `vkWaitSemaphores` fails (device lost), the completer logs, sets every pending Signal and stops,
	 *	as if shutdown() ran. Waiters cannot tell a released Signal from a reached one; read the counter if it matters.
	 */
	class VkTimeline {
	public:
		using this_type = VkTimeline;

	private:
		using signal_entry = std::pair<u64, sptr<engine::scheduler::Signal>>;

	public:
		explicit VkTimeline(ref<const ::vk::Device> device_, const u64 retainValues_ = 8uLL);

		VkTimeline(ref<const this_type>) = delete;

		VkTimeline(mref<this_type>) = delete;

		~VkTimeline();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	private:
		VkDevice _device;
		VkSemaphore _timeline;
		VkSemaphore _wake;
		u64 _retain;
		std::atomic<u64> _next { 0uLL };
		// Non-completer callers blocked on or about to take _lock; the completer yields after a timeout.
		mutable std::atomic<u32> _contenders { 0uL };

		// Guards everything below; held while Signals are set so pruning never races the completer.
		mutable concurrent::SpinMutex _lock;
		// Sorted by value, ascending.
		Vector<signal_entry> _signals;
		sptr<engine::scheduler::Signal> _reached = make_sptr<engine::scheduler::Signal>();
		u64 _completed = 0uLL;
		u64 _waitingFor = ~0uLL;
		u64 _wakeValue = 0uLL;
		bool _stopped = false;

		std::thread _completer;
		std::once_flag _joinOnce;

	public:
		[[nodiscard]] VkSemaphore semaphore() const noexcept;

		/**
		 * @returns The next value to signal; the submitter puts it into a submit's signal list.
		 */
		[[nodiscard]] u64 signal() noexcept;

		/**
		 * @returns The highest value signal() handed out, 0 if none.
		 */
		[[nodiscard]] u64 reserved() const noexcept;

		/**
		 * @returns The counter the GPU reached; 0 when the read fails (conservative).
		 */
		[[nodiscard]] u64 completed() const;

		/**
		 * @details Reads the counter under the lock and sets every pending Signal it reached, so a reached `value_`
		 *	returns set without waiting on the completer.
		 * @returns The Signal set once the counter reaches `value_`; the caller's share keeps it alive.
		 */
		[[nodiscard]] sptr<engine::scheduler::Signal> waitable(const u64 value_);

		/**
		 * @details Idempotent; releases every waiter and joins the completer.
		 */
		void shutdown();

	public:
		// Test hook: the value the completer last targeted (~0 when nothing is pending); observes that it is about to block.
		[[nodiscard]] u64 waitingFor() const noexcept;

	private:
		void complete();

		// Requires _lock; tells the completer to re-evaluate.
		void wakeLocked() noexcept;

		// Requires _lock.
		void releaseAllLocked() noexcept;

		// Requires _lock; the first pending entry above `value_`.
		[[nodiscard]] Vector<signal_entry>::iterator upperBound(const u64 value_) noexcept;
	};
}
