#include "EditStage.hpp"

#include "ActionManager.hpp"
#include "EditPipeline.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Input.Schedule;
import Engine.Observability;
import Engine.Scheduler;

using namespace hg::editor;
using namespace hg::engine::scheduler;
using namespace hg;

namespace obs = hg::engine::obs;

EditStage::EditStage(mref<identifier_type> identifier_, const pipeline_handle_type pipeline_) :
	PipelineStage(::hg::move(identifier_), pipeline_) {}

EditStage::~EditStage() noexcept = default;

void EditStage::staticDispatch(ref<const StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[] {
				const obs::CoarseSpan<"Editor.Edit"> span {};
				if (const auto manager = engine::Engine::getEngine()->getModules().getSubModule(ActionDepKey)) {
					static_cast<ptr<ActionManager>>(manager)->applyEdits();
				}
				return true;
			}
		)
	);
}

void EditStage::dynamicDispatch(ref<const DynamicStageDispatcher> dispatcher_) {}

namespace hg::engine::acs {
	class Registry;
}
namespace hg::engine::scene {
	class SceneBase;
}

namespace {
	constexpr graph::AccessKey writes[] = {
		graph::AccessKey::of<engine::acs::Registry>(),
		graph::AccessKey::of<engine::scene::SceneBase>()
	};
}

graph::StageDecl EditStage::decl() const noexcept {
	static const string_view after[] = { engine::core::schedule::CorePipeline::Teardown };
	static const string_view before[] = { engine::input::schedule::InputPipeline::InputTick };
	return { .name = EditPipeline::Edit, .reads = {}, .writes = writes, .after = after, .before = before };
}
