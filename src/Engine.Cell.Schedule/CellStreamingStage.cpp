module Engine.Cell.Schedule;

import Engine.ACS;
import Engine.ACS.Schedule;
import Engine.Cell;
import Engine.Core;
import Engine.Level;
import Engine.Observability;
import Engine.Scene;
import Engine.Scene.Schedule;

using namespace hg::engine::cell::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

CellStreamingStage::CellStreamingStage(
	ref<const StageIdentifier> identifier_,
	const pipeline_handle_type pipeline_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

CellStreamingStage::~CellStreamingStage() = default;

void CellStreamingStage::staticDispatch(ref<const scheduler::StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[]() {
				obs::CoarseSpan<"Cell.CellStreaming"> span {};
				const auto engine = Engine::getEngine();
				/* No teardown() overlap: it runs in TeardownStage, which writes Registry and SceneBase as this stage does (decl). */
				for (const auto& ctx : engine->getUniverseContexts()) {
					const auto universe = ctx->getCurrentUniverse();
					if (not universe || not universe->hasCellStreaming()) {
						continue;
					}

					universe->getCellStreaming().step();
				}
				return true;
			}
		)
	);
}

void CellStreamingStage::dynamicDispatch(ref<const scheduler::DynamicStageDispatcher> dispatcher_) {}

/* The scheduler must not name cell types, so the stage that writes the residency declares it as a resource. */
template <>
struct hg::engine::scheduler::graph::access_resource<hg::engine::cell::CellResidency> : std::true_type {};

namespace {
	constexpr static graph::AccessKey reads[] = {
		graph::AccessKey::of<engine::core::Timing>()
	};
	// shortcut: writes the whole Registry and SceneBase while activation spawns actors, narrow when per-cell access keys exist (gate 8b)
	constexpr static graph::AccessKey writes[] = {
		graph::AccessKey::of<engine::acs::Registry>(),
		graph::AccessKey::of<engine::scene::SceneBase>(),
		graph::AccessKey::of<engine::cell::CellResidency>()
	};
}

graph::StageDecl CellStreamingStage::decl() const noexcept {
	static const string_view after[] = { engine::acs::schedule::ActorPipeline::ActorTickPrePhysics };
	// shortcut: no before = { ActorReactPrePhysics }, the stage does not exist on master (G-react)
	static const string_view before[] = { engine::scene::schedule::ScenePipeline::SceneBroadcastPrePhysics };
	return { .name = CellStreamingPipeline::CellStreaming, .reads = reads, .writes = writes, .after = after, .before = before };
}
