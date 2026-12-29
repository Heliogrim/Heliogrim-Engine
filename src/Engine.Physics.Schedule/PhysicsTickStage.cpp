#include "PhysicsTickStage.hpp"

#include <Engine.Physics.Schedule/PhysicsPipeline.hpp>

import Engine.Core;
import Engine.Core.Schedule;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Scene;
import Engine.Scene.Schedule;

using namespace hg::engine::physics::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

PhysicsTickStage::PhysicsTickStage(ref<const StageIdentifier> identifier_, pipeline_handle_type pipeline_) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

PhysicsTickStage::~PhysicsTickStage() = default;

void PhysicsTickStage::staticDispatch(ref<const StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[] static {

				const auto deltaTime = core::Timing::getDeltaTime();

				const auto engine = Engine::getEngine();
				for (auto& context : engine->getUniverseContexts()) {
					const auto universe = context->getCurrentUniverse();
					if (universe == nullptr || universe->getScene() == nullptr) {
						continue;
					}

					const auto system = universe->getScene()->getSceneSystem<PhysicsSceneSystem>();
					if (auto world = system->world(); world.has_value()) {
						// A step without time moves nothing, but Jolt frees the tree nodes of removed bodies only in a step.
						world->step(universe->isSimulating() ? static_cast<float>(deltaTime) : 0.F, 1u);
					}
				}
				return true;
			}
		)
	);
}

void PhysicsTickStage::dynamicDispatch(ref<const DynamicStageDispatcher>) {}

namespace hg::engine::acs {
	class Registry;
}

namespace hg::engine::core {
	class Timing;
}
namespace hg::engine::scene {
	class SceneBase;
}
namespace hg::engine::physics {
	class PhysicsSceneSystem;
}

namespace {
	static constexpr graph::AccessKey Reads[] = {
		graph::AccessKey::of<engine::core::Timing>(), graph::AccessKey::of<engine::scene::SceneBase>(),
		// The step reads no component, but none may be written while it runs.
		graph::AccessKey::of<engine::acs::Registry>()
	};
	static constexpr graph::AccessKey Writes[] = { graph::AccessKey::of<engine::physics::PhysicsSceneSystem>() };
}

graph::StageDecl PhysicsTickStage::decl() const noexcept {
	static const string_view after[] = {
		engine::core::schedule::CorePipeline::TickBegin, engine::scene::schedule::ScenePipeline::SceneUpdatePrePhysics
	};
	return {
		.name = engine::physics::schedule::PhysicsPipeline::PhysicsTick,
		.reads = Reads,
		.writes = Writes,
		.after = after,
		.before = {}
	};
}
