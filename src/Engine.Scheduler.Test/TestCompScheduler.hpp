#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Scheduler;
import std;
#endif

namespace hg::engine {
	class TestCompScheduler final :
		public CompScheduler {
	public:
		TestCompScheduler() :
			CompScheduler() {}

		~TestCompScheduler() override = default;

	public:
		[[nodiscard]] ptr<scheduler::Schedule> testGetSchedule() const noexcept {
			return _schedule.get();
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
