#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg::test {
	/* Keeps the task a stage enqueues, so a test can run it on its own thread. */
	class StageTaskCapture {
	private:
		uptr<const engine::scheduler::task::RepetitiveTask> _task;

	public:
		/* Null when the stage enqueues nothing. */
		[[nodiscard]] static uptr<const engine::scheduler::task::RepetitiveTask> from(ref<engine::scheduler::PipelineStage> stage_) {
			auto capture = StageTaskCapture {};
			stage_.staticDispatch(engine::scheduler::StaticStageDispatcher { &capture, &StageTaskCapture::enqueue });
			return ::hg::move(capture._task);
		}

	private:
		void enqueue(mref<non_owning_rptr<const engine::scheduler::task::TaskDelegate>> task_) {
			_task.reset(static_cast<ptr<const engine::scheduler::task::RepetitiveTask>>(task_));
		}
	};
}
