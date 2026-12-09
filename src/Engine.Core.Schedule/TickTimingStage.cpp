#include "TickTimingStage.hpp"

#include "CorePipeline.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Observability;

using namespace hg::engine::scheduler;
using namespace hg::engine::core;
using namespace hg;

namespace obs = hg::engine::obs;

namespace {
	/** Last frame's delta in milliseconds, set once per frame by the loop driver. */
	constinit obs::Gauge<double> frameTimeMs { "Core.FrameTimeMs" };
}

schedule::TickTimingStage::TickTimingStage(mref<identifier_type> identifier_, pipeline_handle_type pipeline_) :
	PipelineStage(::hg::move(identifier_), pipeline_) {}

schedule::TickTimingStage::~TickTimingStage() noexcept = default;

void schedule::TickTimingStage::staticDispatch(cref<StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[frame = u64 { 0uLL }]() mutable {
				// the frame driver: marks the frame (gate sampling, counters) and drains the rings off the frame lane
				obs::markFrame(frame++);
				obs::submitFrameDrain();
				const obs::CoarseSpan<"Loop.TickTiming"> span {};
				Engine::getEngine()->getTiming().updateTimings();
				frameTimeMs.set(static_cast<double>(Timing::getDeltaTime()) * 1000.0);
				return true;
			}
		)
	);
}

void schedule::TickTimingStage::dynamicDispatch(cref<DynamicStageDispatcher> dispatcher_) {
	// __noop();
}

namespace hg::engine::core {
	class Timing;
}

namespace {
	static constexpr graph::AccessKey Writes[] = { graph::AccessKey::of<engine::core::Timing>() };
}

graph::StageDecl schedule::TickTimingStage::decl() const noexcept {
	return {
		.name = engine::core::schedule::CorePipeline::TickBegin,
		.reads = {},
		.writes = Writes,
		.after = {}
	};
}
