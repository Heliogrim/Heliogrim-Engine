#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
import std;
#endif

namespace hg::engine {
	class TestCompScheduler final :
		public CompScheduler {
	public:
		TestCompScheduler() :
			CompScheduler() {}

		explicit TestCompScheduler(ref<const Opt<scheduler::thread::CacheTopology>> topology_) :
			CompScheduler(),
			_topology(topology_) {}

		~TestCompScheduler() override = default;

	private:
		Opt<scheduler::thread::CacheTopology> _topology;
		mutable u32 _topologyQueries = 0uL;

	protected:
		[[nodiscard]] scheduler::thread::CacheTopology cacheTopology() const override {
			++_topologyQueries;
			return _topology.has_value() ? *_topology : CompScheduler::cacheTopology();
		}

	public:
		[[nodiscard]] ptr<scheduler::Schedule> testGetSchedule() const noexcept {
			return _schedule.get();
		}

		[[nodiscard]] u32 testGetTopologyQueries() const noexcept {
			return _topologyQueries;
		}

		[[nodiscard]] ref<scheduler::fiber::FiberPool> testGetFiberPool() noexcept {
			return _fiberPool;
		}
	};
}

namespace hg::test {
	inline void execIn(
		const nmpt<engine::Scheduler> scheduler_,
		const engine::scheduler::CacheGroup group_,
		std::function<void()> fn_
	) {
		auto task = engine::scheduler::task::make_task(std::move(fn_));
		task->cacheGroup = group_;
		scheduler_->exec(std::move(task));
	}
}
