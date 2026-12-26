#pragma once

#include <Engine.Common/Sal.hpp>

#include "../Fiber/Fiber.hpp"
#include "../Fiber/FiberPool.hpp"
#include "../Process/Schedule.hpp"
#include "../Thread/Thread.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler::worker {
	class Worker final {
	public:
		/**
		 * Constructor
		 *
		 * @param schedule_ The schedule to work with.
		 * @param fiberPool_ The fiber pool.
		 * @param slot_ The dense worker slot (0 .. workerCount-1).
		 */
		Worker(
			_In_ non_owning_rptr<Schedule> schedule_,
			_In_ ptr<fiber::FiberPool> fiberPool_,
			_In_ const u32 slot_
		) noexcept;

		/**
		 * Destructor
		 */
		~Worker();

		/**
		 * Copy - Constructor
		 *
		 * @param  other_ The other.
		 */
		Worker(const Worker& other_) = delete;

		/**
		 * Move Constructor
		 *
		 * @param  other_ The other.
		 */
		Worker(const Worker&& other_) = delete;

		/**
		 * Copy Assignment operator
		 *
		 * @param  other_ The other.
		 *
		 * @returns A reference to this.
		 */
		Worker& operator=(const Worker& other_) = delete;

		/**
		 * Move assignment operator
		 *
		 * @param [in,out] other_ The other.
		 *
		 * @returns A reference to this.
		 */
		Worker& operator=(Worker&& other_) = delete;

		/**
		 * Starts this 
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool start();

		/**
		 * Check whether worker is ready
		 *
		 * @returns True if this is ready, otherwise false.
		 */
		[[nodiscard]] bool ready() const noexcept;

		/**
		 * Requests the worker loop to exit; a parked worker needs a `Schedule::wakeAll` afterwards.
		 */
		void requestStop() noexcept;

		/**
		 * Whether `requestStop` was called; pairs with its release store.
		 */
		[[nodiscard]] bool stopRequested() const noexcept;

		/**
		 * Joins this 
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool join();

		/**
		 * Destroys this 
		 *
		 * @returns True if it succeeds, false if it fails.
		 */
		[[nodiscard]] bool destroy();

		/**
		 * Gets the underlying schedule
		 *
		 * @returns A const pointer to a schedule object.
		 */
		[[nodiscard]] const non_owning_rptr<Schedule> schedule() const noexcept;

	private:
		std::atomic<bool> _interrupt { false };
		std::atomic<bool> _ready { false };

	private:
		fiber::Fiber::handle_type _fiber;

	private:
		/**
		 * Sets fiber handle
		 *
		 * @param  fiber_ The fiber.
		 */
		void setFiberHandle(fiber::Fiber::handle_type fiber_) noexcept;

	private:
		ptr<fiber::FiberPool> _fiberPool;

	public:
		/**
		 * Get the fiber pool
		 *
		 * @returns A ptr&lt;fiber::FiberPool&gt;
		 */
		[[nodiscard]] ptr<fiber::FiberPool> fiberPool() const noexcept;

	private:
		non_owning_rptr<Schedule> _schedule;
		thread::Thread _thread;
		u32 _slot;

	private:
		static void handle(void* args_);
	};
}
