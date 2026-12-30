#include "FiberJobSystem.hpp"

/**/

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg::engine::scheduler;
using namespace hg;

FiberJobSystem::FiberJobSystem(
	ref<Scheduler> scheduler_,
	const u32 width_,
	const u32 maxJobs_,
	const u32 maxBarriers_
) :
	_scheduler(scheduler_),
	_width(width_),
	_maxJobs(maxJobs_),
	_maxBarriers(maxBarriers_),
	_inFlight(0u),
	_peakInFlight(0u),
	_unfinished(0u) {

	if (width_ == 0u) {
		::hg::panic("FiberJobSystem: width must not be zero.");
	}

	if (not std::has_single_bit(maxJobs_)) {
		::hg::panic("FiberJobSystem: maxJobs must be a power of two.");
	}

	_jobs.Init(maxJobs_, maxJobs_);
	_barriers.Init(maxBarriers_, std::bit_ceil(maxBarriers_));
}

FiberJobSystem::~FiberJobSystem() {

	/* Real pending work is a queued job whose body never returned: that is a caller bug, not a tail. */
	const auto pending = withLock(
		_readyLock,
		[&] { return _unfinished != 0u || not _ready.empty(); }
	);
	if (pending) {
		::hg::panic("FiberJobSystem: destroyed while jobs are queued, ready or running.");
	}

	/* Every body returned; only the release and cap-slot tail of the last jobs is left, and it runs no user code. */
	while (withLock(_readyLock, [&] { return _inFlight != 0u; })) {
		std::this_thread::yield();
	}
}

int FiberJobSystem::GetMaxConcurrency() const {
	return static_cast<int>(_width);
}

FiberJobSystem::JobHandle FiberJobSystem::CreateJob(
	const ptr<const char> name_,
	JPH::ColorArg color_,
	ref<const JobFunction> function_,
	const u32 numDeps_
) {
	/* The wrapper counts the body as finished before Jolt fires the barrier, so a destroy right after a wait is safe. */
	const auto index = _jobs.ConstructObject(
		name_,
		color_,
		this,
		[this, function_] {
			function_();
			bodyDone();
		},
		numDeps_
	);
	if (index == JPH::FixedSizeFreeList<Job>::cInvalidObjectIndex) {
		::hg::panic("FiberJobSystem: job pool exhausted (maxJobs = " + std::to_string(_maxJobs) + ").");
	}


	auto* const job = &_jobs.Get(index);
	auto handle = JobHandle { job };
	if (numDeps_ == 0u) {
		QueueJob(job);
	}

	return handle;
}

ptr<FiberJobSystem::Barrier> FiberJobSystem::CreateBarrier() {
	const auto index = _barriers.ConstructObject();
	if (index == JPH::FixedSizeFreeList<FiberBarrier>::cInvalidObjectIndex) {
		::hg::panic("FiberJobSystem: barrier pool exhausted (maxBarriers = " + std::to_string(_maxBarriers) + ").");
	}

	return &_barriers.Get(index);
}

void FiberJobSystem::DestroyBarrier(const ptr<Barrier> barrier_) {
	_barriers.DestructObject(static_cast<ptr<FiberBarrier>>(barrier_));
}

void FiberJobSystem::WaitForJobs(const ptr<Barrier> barrier_) {
	::hg::assertrt(not thread::self::isAffine());

	if (_scheduler.isStopping()) {
		::hg::panic("FiberJobSystem: WaitForJobs after the scheduler began stopping");
	}

	static_cast<ptr<FiberBarrier>>(barrier_)->wait();
}

void FiberJobSystem::QueueJob(const ptr<Job> job_) {
	/* The queue owns one reference until the job ran, released in runJob. */
	job_->AddRef();
	const auto lane = resolveLane(Lane::eInherit);
	const auto cacheGroup = resolveCacheGroup(CacheGroup::eInherit);
	if (tryAdmit(job_, lane, cacheGroup)) {
		submit(job_, lane, cacheGroup);
	}
}

void FiberJobSystem::QueueJobs(const ptr<ptr<Job>> jobs_, const u32 count_) {
	for (auto i = 0u; i < count_; ++i) {
		QueueJob(jobs_[i]);
	}
}

void FiberJobSystem::FreeJob(const ptr<Job> job_) {
	_jobs.DestructObject(job_);
}

/**/

FiberJobSystem::FiberBarrier::FiberBarrier() {
	_counter.emplace(0u);
}

FiberJobSystem::FiberBarrier::~FiberBarrier() = default;

void FiberJobSystem::FiberBarrier::AddJob(ref<const JobHandle> job_) {
	_counter->add(1u);

	/* Pairs with the acquire fence in OnJobFinished: the add above is visible before the job can report done. */
	std::atomic_thread_fence(std::memory_order_release);
	if (not job_.GetPtr()->SetBarrier(this)) {
		/* The job finished before it joined, so OnJobFinished never fires for it. */
		_counter->done();
	}
}

void FiberJobSystem::FiberBarrier::AddJobs(const ptr<const JobHandle> jobs_, const u32 count_) {
	for (auto i = 0u; i < count_; ++i) {
		AddJob(jobs_[i]);
	}
}

void FiberJobSystem::FiberBarrier::wait() {
	_counter->wait();

	/* The counter is single-use, so the barrier re-arms with a fresh one. */
	_counter.emplace(0u);
}

void FiberJobSystem::FiberBarrier::OnJobFinished([[maybe_unused]] const ptr<Job> job_) {
	std::atomic_thread_fence(std::memory_order_acquire);
	_counter->done();
}

/**/

bool FiberJobSystem::tryAdmit(const ptr<Job> job_, const Lane lane_, const CacheGroup cacheGroup_) {
	return withLock(
		_readyLock,
		[&] {
			++_unfinished;
			if (_inFlight < _width) {
				_peakInFlight = std::max(_peakInFlight, ++_inFlight);
				return true;
			}

			_ready.push_back(ReadyEntry { job_, lane_, cacheGroup_ });
			return false;
		}
	);
}

void FiberJobSystem::runJob(const ptr<Job> job_) {
	job_->Execute();
	job_->Release();

	const auto next = withLock(
		_readyLock,
		[&]() -> Opt<ReadyEntry> {
			if (_ready.empty()) {
				--_inFlight;
				return None;
			}

			auto front = _ready.front();
			_ready.pop_front();
			return SomeVal(front);
		}
	);

	if (next.has_value()) {
		submit(next->job, next->lane, next->cacheGroup);
	}
}

void FiberJobSystem::bodyDone() {
	withLock(_readyLock, [&] { --_unfinished; });
}

void FiberJobSystem::submit(const ptr<Job> job_, const Lane lane_, const CacheGroup cacheGroup_) {
	/* Scheduler::exec returns void and only logs a failed push in debug builds, so a dropped task cannot be detected here. */
	const auto task = task::make_task([this, job_] { runJob(job_); }, lane_);
	task->cacheGroup = cacheGroup_;
	_scheduler.execResolved(task);
}

u32 FiberJobSystem::peakInFlight() const {
	return withLock(_readyLock, [&] { return _peakInFlight; });
}
