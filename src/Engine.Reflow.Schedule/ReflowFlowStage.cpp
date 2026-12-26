#include "ReflowFlowStage.hpp"

#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Schedule/ReflowPipeline.hpp>

import Engine.Core;
import Engine.Core.Schedule;
import Engine.Graphics.Schedule;
import Engine.Logging;
import Engine.Reflow;
import Engine.Scene.Schedule;
import std;

using namespace hg::engine::reflow::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

ReflowFlowStage::ReflowFlowStage(
	cref<StageIdentifier> identifier_,
	pipeline_handle_type pipeline_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

ReflowFlowStage::~ReflowFlowStage() = default;

void ReflowFlowStage::staticDispatch(cref<StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[]() {

				const auto engine = Engine::getEngine();
				auto& reflow = *static_cast<const ptr<Reflow>>(engine->getModules().getSubModule(ReflowDepKey));
				const auto& manager = ::hg::engine::reflow::WindowManager::get();

				// Above the manager check: must still run after Reflow::stop destroyed the WindowManager.
				::hg::engine::reflow::UiQueue::get().drain();

				ReflowEngine::updateTickVersion();
				reflow.getDataWatcher().tick();
				reflow.getBindingScheduler().tick(std::chrono::steady_clock::now());

				/**/

				if (!manager) {
					// TODO: return false;
					return true;
				}

				/**/

				const auto& wnds = manager->_windows;
				for (const auto& boundWnd : wnds) {

					/*
					reflow::StyleKeyStack stack {};
					boundWnd->window->flow(ctx, clientSize, clientSize, stack);
					 */

					const math::vec2 clientSize = boundWnd->window->getClientSize();
					//auto start = std::chrono::high_resolution_clock::now();

					ReflowState state {};
					auto layoutContext = reflow::LayoutContext {
						math::vec2 { 0.F },
						math::vec2 { clientSize.x, clientSize.y },
						1.F
					};

					state.setRenderTick(ReflowEngine::getGlobalRenderTick());
					ReflowEngine::tick(state, boundWnd->window, std::move(layoutContext));

					/*
					auto end = std::chrono::high_resolution_clock::now();
					IM_DEBUG_LOGF(
						"Next Flex-Flow took: {}",
						std::chrono::duration_cast<std::chrono::microseconds>(end - start)
					);
					*/
				}

				return true;
			}
		)
	);
}

void ReflowFlowStage::dynamicDispatch(cref<DynamicStageDispatcher> dispatcher_) {
	// TODO:
}

namespace hg::engine::reflow {
	class WindowManager;
}
namespace hg::engine::core {
	class Timing;
}
namespace hg::engine::acs {
	class Registry;
}

namespace {
	static constexpr graph::AccessKey Reads[] = { graph::AccessKey::of<engine::core::Timing>() };
	static constexpr graph::AccessKey Writes[] = {
		graph::AccessKey::of<engine::reflow::WindowManager>(),
		graph::AccessKey::of<engine::acs::Registry>()
	};
}

graph::StageDecl ReflowFlowStage::decl() const noexcept {
	static const string_view after[] = { engine::scene::schedule::ScenePipeline::SceneUpdatePostPhysics, engine::core::schedule::CorePipeline::Teardown };
	static const string_view before[] = { engine::graphics::schedule::RenderScenePipeline::RenderTick };
	return {
		.name = engine::reflow::schedule::ReflowPipeline::Tick,
		.reads = Reads,
		.writes = Writes,
		.after = after,
		.before = before
	};
}
