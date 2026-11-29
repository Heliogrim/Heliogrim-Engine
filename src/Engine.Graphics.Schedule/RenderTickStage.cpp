#include "RenderTickStage.hpp"

#include <cassert>
#include <Engine.Graphics.Schedule/RenderScenePipeline.hpp>

#ifdef _PROFILING
#endif

#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Render;
import Engine.Graphics.Scene;
import Engine.Logging;
import Engine.Scene.Schedule;

using namespace hg::engine::graphics::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

RenderTickStage::RenderTickStage(
	cref<StageIdentifier> identifier_,
	pipeline_handle_type pipeline_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

RenderTickStage::~RenderTickStage() = default;

void RenderTickStage::staticDispatch(cref<StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[this]() {
				tickTargets();
				return true;
			}
		)
	);
}

void RenderTickStage::dynamicDispatch(cref<DynamicStageDispatcher> dispatcher_) {
	// TODO:
}

void RenderTickStage::tickTargets() {
	const auto targets = engine::Graphics::get()->getSceneManager()->selectInvokeTargets();

	for (const auto& target : targets) {
		invokeRenderTarget(target);
	}

	/**
	 * Debug Metrics
	 */
	static concurrent::RingBuffer<std::chrono::nanoseconds> timeBuffer { 17 };

	static auto lastFrame = std::chrono::high_resolution_clock::now();
	const auto now = std::chrono::high_resolution_clock::now();

	auto duration { std::chrono::duration_cast<std::chrono::nanoseconds>(now - lastFrame) };
	timeBuffer.try_push(std::move(duration));

	if (timeBuffer.full()) {
		std::chrono::nanoseconds tmp {};
		timeBuffer.try_pop(tmp);
	}

	lastFrame = now;

	/**/

	std::chrono::nanoseconds accValue {};
	u32 accCount { 0uL };
	for (const auto& entry : timeBuffer.unsafe_container()) {
		if (entry.count() > 0) {
			accValue += entry;
			++accCount;
		}
	}

	const double avg { static_cast<double>(accValue.count()) / static_cast<double>(accCount) };
	const double diff { static_cast<double>(duration.count()) / 1000'000.0 };

	// TODO: Capture report stats : reportStats(static_cast<float>(1000'000'000.0 / avg), static_cast<float>(diff));
}

void RenderTickStage::invokeRenderTarget(cref<smr<RenderTarget>> target_) const {
	SCOPED_STOPWATCH

	/**
	 * Tick RenderTarget
	 */
	if (not target_->ready()) {
		IM_DEBUG_LOG(
			"Tried to tick an unready RenderTarget. Please ensure the completness of RenderTargets before ticking/dispatching..."
		);
		return;
	}

	if (target_->driven()) {
		try {
			(void)target_->drive(target_->nextFrame());
		} catch (const std::exception& error_) {
			// skip this target's frame; the render tick and the other targets go on
			IM_CORE_ERRORF("Render target frame failed: {}", error_.what());
		}

		return;
	}

	const auto renderPass = target_->next();

	if (not renderPass) {
		IM_DEBUG_LOG("Skipping graphics tick due to missing RenderPass (No next Swapchain Image) at RenderTarget");
		return;
	}

	target_->update();

	const auto result = target_->finish({});
	assert(result != RenderEnqueueResult::eFailed);
}

namespace hg::engine::scene {
	class SceneBase;
}
namespace hg::engine::reflow {
	class WindowManager;
}
namespace hg::engine::graphics::scene {
	class RenderSceneManager;
}

namespace {
	static constexpr graph::AccessKey Reads[] = {
		graph::AccessKey::of<engine::scene::SceneBase>(), graph::AccessKey::of<engine::reflow::WindowManager>()
	};
	static constexpr graph::AccessKey Writes[] = { graph::AccessKey::of<engine::graphics::scene::RenderSceneManager>() };
}

graph::StageDecl RenderTickStage::decl() const noexcept {
	static const string_view after[] = {
		engine::scene::schedule::ScenePipeline::SceneUpdatePostPhysics, engine::core::schedule::CorePipeline::Teardown
	};
	static const string_view before[] = { engine::scene::schedule::ScenePipeline::ScenePostProcess };
	return {
		.name = engine::graphics::schedule::RenderScenePipeline::RenderTick,
		.reads = Reads,
		.writes = Writes,
		.after = after,
		.before = before
	};
}
