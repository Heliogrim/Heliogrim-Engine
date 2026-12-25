#pragma once

#include "CompositeDispatcher.hpp"
#include "StagePipeline.hpp"
#include "../Graph/TaskGraph.hpp"
#include "../Waitable/Signal.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::scheduler {
	class CompositeSlot;
}

namespace hg::engine::scheduler::fiber {
	class Fiber;
}

namespace hg::engine::scheduler {
	class CompositePipeline :
		public StageRegister,
		public CompositeDispatcher {
	public:
		using this_type = CompositePipeline;

	private:
		// set in _activeCalls once the frame ended under stop
		constexpr static u32 stoppedBit = 1uL << 31;

	public:
		CompositePipeline(const non_owning_rptr<class Schedule> schedule_);

		~CompositePipeline() override;

	public:
		void setup();

		void start();

		void stop();

		/**
		 * Runs fn_ between TickEnd and the next TickBegin, then resumes the frames.
		 *
		 * @details Call from a general-lane fiber, never a stage task (not enforced). Requires a started pipeline;
		 *  must not re-enter or race stop(). fn_ must not post to a stage, as none runs until it returns;
		 *  Debug builds assert this for the calling fiber.
		 */
		void runBetweenFrames(FnRef<void()> fn_);

		void destroy();

	private:
		/**
		 * Schedule
		 */
		non_owning_rptr<class Schedule> _schedule;
		std::atomic_flag _stopping;
		// set by startFrame(), cleared by the frame end that stops; stop() and runBetweenFrames() require it
		std::atomic_flag _running;
		Signal _stopped;
		// the fiber inside runBetweenFrames(); relaxed, as only that fiber can match it
		std::atomic<ptr<fiber::Fiber>> _windowFiber;

	public:
		[[nodiscard]] const non_owning_rptr<class Schedule> getSchedule() const noexcept;

	private:
		/**
		 * Registered unique schedule stages
		 */
		DenseMap<string, uptr<Stage>> _stages;
		Vector<uptr<PipelineStage>> _pipelineStages;

	public:
		[[nodiscard]] Opt<ref<const Stage>> registerStage(mref<uptr<PipelineStage>> stage_) override;

		[[nodiscard]] Opt<ref<const Stage>> getStage(cref<string> identifier_) const noexcept override;

		void removeStage(ref<const Stage> stage_) override;

	private:
		/**
		 * Pipelines to consider
		 */
		Vector<uptr<StagePipeline>> _pipelines;

	public:
		const non_owning_rptr<const StagePipeline> addPipeline(mref<uptr<StagePipeline>> pipeline_);

		void removePipeline(const non_owning_rptr<StagePipeline> pipeline_);

	private:
		/**
		 * Built stage graph and per-frame counters
		 */
		graph::Graph _graph;
		Vector<Vector<ptr<PipelineStage>>> _nodeStages;
		Vector<u16> _slotOfNode;
		uptr<std::atomic<u16>[]> _pending;
		std::atomic<u16> _remaining;
		u32 _maxInFlight;
		// runner calls inside complete(), plus stoppedBit once the frame ended under stop
		std::atomic<u32> _activeCalls;

	private:
		Vector<uptr<CompositeSlot>> _slots;

	public:
		void setMaxInFlight(const u32 count_) noexcept;

		[[nodiscard]] ref<const graph::Graph> graph() const noexcept;

		[[nodiscard]] bool isStopping() const noexcept;

		void complete(const non_owning_rptr<CompositeSlot> slot_);

	public:
		void pushTask(
			const non_owning_rptr<const Stage> stage_,
			mref<task_handle_type> task_
		) override;

	private:
		void startFrame();

		void dispatch(const u16 node_);
	};
}
