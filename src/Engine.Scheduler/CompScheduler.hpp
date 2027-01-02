#pragma once

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Sal.hpp>

#include "Scheduler.hpp"
#include "Pipeline/CompositePipeline.hpp"
#include "Process/Schedule.hpp"
#include "Thread/CacheTopology.hpp"
#include "Worker/Worker.hpp"

namespace hg::engine::scheduler {
	/**
	 * Worker count for a machine with logical_ threads, keeping reserve_ of them free (0 selects floor(log2(logical_)) + hot).
	 */
	[[nodiscard]] u32 autoWorkerCount(u32 logical_, u32 reserve_) noexcept;
}

namespace hg::engine {
	class CompScheduler /* TODO: final */ :
		public Scheduler {
	public:
		using aligned_worker = ALIGNED(scheduler::worker::Worker, CACHE_LINE_SIZE);

		using fiber_pool_type = scheduler::fiber::FiberPool;

		using task_type = ::hg::engine::scheduler::task::TaskDelegate;

	public:
		/**
		 * Default constructor
		 *
		 * @author Julius
		 * @date 14.11.2020
		 */
		CompScheduler() noexcept;

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 13.11.2020
		 */
		~CompScheduler() override;

	public:
		/**
		 * Setups the given workers
		 *
		 * @author Julius
		 * @date 13.11.2020
		 *
		 * @param  workers_ The workers (0 derives the count from the reserve).
		 * @param  reserve_ Logical threads left to non-worker threads (0 selects the default).
		 */
		void setup(u32 workers_, u32 reserve_, ref<const scheduler::LanePolicyConfig> lanes_) override;

		void finalize() override;

		void destroy() override;

	public:
		/**
		 * Delays a task_ for ticks_
		 *
		 * @author Julius
		 * @date 13.11.2020
		 *
		 * @param [in] task_ The task.
		 * @param 	   ticks_ The ticks.
		 */
		void delay(_In_ mref<task_handle_type> task_, const u32 ticks_) override;

		/**
		 * Executes the given task
		 *
		 * @author Julius
		 * @date 16.11.2020
		 *
		 * @param [in] task_ The task.
		 */
		void exec(_In_ mref<task_handle_type> task_) override;

		void execResolved(_In_ mref<task_handle_type> task_) override;

		void execBoostable(_In_ mref<task_handle_type> task_, _In_ ptr<scheduler::BoostCell> cell_) override;

	public:
		[[nodiscard]] const non_owning_rptr<scheduler::CompositePipeline> getCompositePipeline() const noexcept override;

	public:
		bool execOnStage(
			mref<task_handle_type> task_,
			const non_owning_rptr<const scheduler::Stage> stage_
		) override;

		bool execOnStages(
			mref<task_handle_type> task_,
			const non_owning_rptr<const scheduler::Stage> begin_,
			const non_owning_rptr<const scheduler::Stage> end_
		) override;

		/**
		 * Gets worker count
		 *
		 * @author Julius
		 * @date 13.11.2020
		 *
		 * @returns The worker count.
		 */
		[[nodiscard]] size_t getWorkerCount() const override;

		/**
		 * True before setup and from the start of destroy; a task that still waits on fiber work at that point never resumes.
		 *
		 * Best-effort detector for a contract violation, not a synchronization point: the worker count is a plain read.
		 */
		[[nodiscard]] bool isStopping() const noexcept override;

		[[nodiscard]] u64 queued(const scheduler::Lane lane_) const override;

		/**
		 * Waits this 
		 *
		 * @author Julius
		 * @date 13.11.2020
		 */
		void wait() const override;

	private:
		u32 _workerCount;
		aligned_worker* _workers;

	protected:
		/** The fiber pool */
		fiber_pool_type _fiberPool;

	protected:
		uptr<scheduler::CompositePipeline> _pipeline;
		uptr<scheduler::Schedule> _schedule;

	protected:
		/** The topology setup splits the workers by; asked only with preferCacheGroup on. */
		[[nodiscard]] virtual scheduler::thread::CacheTopology cacheTopology() const;
	};
}
