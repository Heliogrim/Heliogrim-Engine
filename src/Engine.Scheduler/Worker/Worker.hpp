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
		Worker(
			_In_ non_owning_rptr<Schedule> schedule_,
			_In_ ptr<fiber::FiberPool> fiberPool_
		) noexcept;

		~Worker();

		Worker(const Worker& other_) = delete;

		Worker(const Worker&& other_) = delete;

		Worker& operator=(const Worker& other_) = delete;

		Worker& operator=(Worker&& other_) = delete;

		[[nodiscard]] bool start();

		[[nodiscard]] bool ready() const noexcept;

		/**
		 * Requests the worker loop to exit; a parked worker needs a `Schedule::wakeAll` afterwards.
		 */
		void requestStop() noexcept;

		[[nodiscard]] bool join();

		[[nodiscard]] bool destroy();

		[[nodiscard]] const non_owning_rptr<Schedule> schedule() const noexcept;

	private:
		std::atomic<bool> _interrupt { false };
		std::atomic<bool> _ready { false };

	private:
		fiber::Fiber::handle_type _fiber;

	private:
		void setFiberHandle(fiber::Fiber::handle_type fiber_) noexcept;

	private:
		ptr<fiber::FiberPool> _fiberPool;

	public:
		[[nodiscard]] ptr<fiber::FiberPool> fiberPool() const noexcept;

	private:
		non_owning_rptr<Schedule> _schedule;
		thread::Thread _thread;

	private:
		static void handle(void* args_);
	};
}
