#include "PhysicsReadbackStage.hpp"

#include "PhysicsPipeline.hpp"

import Engine.ACS;
import Engine.Core;
import Engine.Physics.Scene;
import Engine.Scene;

using namespace hg::engine::physics::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

PhysicsReadbackStage::PhysicsReadbackStage(
	ref<const StageIdentifier> identifier_,
	pipeline_handle_type pipeline_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

PhysicsReadbackStage::~PhysicsReadbackStage() = default;

void PhysicsReadbackStage::staticDispatch(ref<const StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[] static {
				const auto engine = Engine::getEngine();
				auto& registry = *engine::ActorModule::get()->getRegistry();
				for (const auto universe : core::simulatingUniverses(engine->getUniverseContexts())) {
					if (universe->getScene() == nullptr) {
						continue;
					}

					const auto system = universe->getScene()->getSceneSystem<PhysicsSceneSystem>();
					system->readback();
				}
				static_cast<void>(registry.closeChanges());
				return true;
			}
		)
	);
}

void PhysicsReadbackStage::dynamicDispatch(ref<const DynamicStageDispatcher>) {}

namespace hg::engine::acs {
	class Registry;
}
namespace hg::engine::scene {
	class SceneBase;
}
namespace hg::engine::physics {
	class PhysicsSceneSystem;
}

namespace {
	constexpr graph::AccessKey Reads[] = { graph::AccessKey::of<engine::scene::SceneBase>() };
	constexpr graph::AccessKey Writes[] = {
		graph::AccessKey::of<engine::acs::Registry>(), graph::AccessKey::of<engine::physics::PhysicsSceneSystem>()
	};
}

graph::StageDecl PhysicsReadbackStage::decl() const noexcept {
	static const string_view after[] = { engine::physics::schedule::PhysicsPipeline::PhysicsTick };
	return {
		.name = engine::physics::schedule::PhysicsPipeline::PhysicsReadback,
		.reads = Reads,
		.writes = Writes,
		.after = after,
		.before = {}
	};
}
