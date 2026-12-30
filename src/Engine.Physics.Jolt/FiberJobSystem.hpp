#pragma once

/* Jolt stays textual and has to precede every import in a TU (`import std;` forbids std headers after it). */
#include <Jolt/Jolt.h>

#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/JobSystem.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine::physics {
	/**
	 * Runs Jolt jobs as scheduler tasks, at most `width` of them in flight at once.
	 *
	 * Jobs over the cap wait in a FIFO ready list and are submitted as running jobs end.
	 * `WaitForJobs` parks the calling fiber or thread; it never executes jobs itself.
	 */
	class FiberJobSystem final :
		public JPH::JobSystem {
	public:
		using this_type = FiberJobSystem;

	public:
		FiberJobSystem(ref<Scheduler> scheduler_, const u32 width_, const u32 maxJobs_ = 2048u, const u32 maxBarriers_ = 8u);

		FiberJobSystem(ref<const this_type>) = delete;

		FiberJobSystem(mref<this_type>) = delete;

		~FiberJobSystem() override;

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

		ref<this_type> operator=(mref<this_type>) = delete;

	public:
		[[nodiscard]] int GetMaxConcurrency() const override;

		[[nodiscard]] JobHandle CreateJob(
			const ptr<const char> name_,
			JPH::ColorArg color_,
			ref<const JobFunction> function_,
			const u32 numDeps_ = 0u
		) override;

		[[nodiscard]] ptr<Barrier> CreateBarrier() override;

		void DestroyBarrier(const ptr<Barrier> barrier_) override;

		void WaitForJobs(const ptr<Barrier> barrier_) override;

	protected:
		void QueueJob(const ptr<Job> job_) override;

		void QueueJobs(const ptr<ptr<Job>> jobs_, const u32 count_) override;

		void FreeJob(const ptr<Job> job_) override;

	private:
		class FiberBarrier final :
			public Barrier {
		public:
			FiberBarrier();

			~FiberBarrier() override;

		public:
			void AddJob(ref<const JobHandle> job_) override;

			void AddJobs(const ptr<const JobHandle> jobs_, const u32 count_) override;

			void wait();

		protected:
			void OnJobFinished(const ptr<Job> job_) override;

		private:
			Opt<scheduler::JoinCounter> _counter;
		};

	private:
		/* Lane and group are resolved in the context that queued the job, not in the worker that submits it later. */
		struct ReadyEntry {
			ptr<Job> job;
			scheduler::Lane lane;
			scheduler::CacheGroup cacheGroup;
		};

	private:
		ref<Scheduler> _scheduler;
		u32 _width;
		u32 _maxJobs;
		u32 _maxBarriers;

		JPH::FixedSizeFreeList<Job> _jobs;
		JPH::FixedSizeFreeList<FiberBarrier> _barriers;

		/* The cap: every field below is guarded by _readyLock, nothing else touches them. */
		mutable concurrent::SpinMutex _readyLock;
		u32 _inFlight;
		u32 _peakInFlight;
		/* Queued jobs whose body has not returned yet; separates real pending work from a finishing tail. */
		u32 _unfinished;
		Deque<ReadyEntry> _ready;

	private:
		/**
		 * Takes a cap slot or parks the job in the ready list; returns true when the caller has to submit.
		 */
		[[nodiscard]] bool tryAdmit(const ptr<Job> job_, const scheduler::Lane lane_, const scheduler::CacheGroup cacheGroup_);

		/**
		 * Runs one job, then hands its cap slot to the next ready job or gives the slot back.
		 */
		void runJob(const ptr<Job> job_);

		void bodyDone();

		void submit(const ptr<Job> job_, const scheduler::Lane lane_, const scheduler::CacheGroup cacheGroup_);

	public:
		/** Test only: highest in-flight count ever observed under the cap lock. */
		[[nodiscard]] u32 peakInFlight() const;
	};
}
