#include "SceneBroadcastStage.hpp"

#include "ScenePipeline.hpp"

import Engine.ACS;
import Engine.ACS.Schedule;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Input.Schedule;
import Engine.Physics.Schedule;
import Engine.Scene;
import Engine.Scheduler;
import std;

using namespace hg::engine::scene::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

SceneBroadcastStage::SceneBroadcastStage(
	cref<StageIdentifier> identifier_,
	pipeline_handle_type pipeline_,
	mref<SceneBroadcastStageOptions> options_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_),
	_options(::hg::move(options_)) {}

SceneBroadcastStage::~SceneBroadcastStage() = default;

void SceneBroadcastStage::staticDispatch(cref<StaticStageDispatcher> dispatcher_) {

	dispatcher_.enqueue(
		task::make_repetitive_task(
			[this]() {
				auto& registry = *engine::ActorModule::get()->getRegistry();
				auto& clock = registry.changes();
				static_cast<void>(clock.advance());
				registry.teleports().prune(clock.now());

				// Held until the last broadcast ended: a context may drop its universe after this point.
				auto universes = Vector<SharedPtr<engine::core::Universe>> {};
				for (const auto& context : Engine::getEngine()->getUniverseContexts()) {
					if (const auto& universe = context->getCurrentUniverse()) {
						universes.emplace_back(universe);
					}
				}

				if (universes.size() == 1uLL) {
					universes.front()->getScene()->broadcast(_options.flags);

				} else if (not universes.empty()) {
					parallelFor(
						*engine::Scheduler::get(),
						static_cast<BatchCount>(universes.size()),
						[&](const u16 index_, const u16 count_) {
							for (auto i = std::size_t { index_ }; i < universes.size(); i += count_) {
								universes[i]->getScene()->broadcast(_options.flags);
							}
						}
					);
				}
				return true;
			}
		)
	);
}

void SceneBroadcastStage::dynamicDispatch(cref<DynamicStageDispatcher> dispatcher_) {}

namespace hg::engine::acs {
	class Registry;
}
namespace hg::engine::scene {
	class SceneBase;
}

namespace {
	constexpr graph::AccessKey Writes[] = {
		graph::AccessKey::of<engine::acs::Registry>(), graph::AccessKey::of<engine::scene::SceneBase>()
	};
}

graph::StageDecl SceneBroadcastStage::decl() const noexcept {
	static const string_view preAfter[] = {
		engine::core::schedule::CorePipeline::TickBegin, engine::input::schedule::InputPipeline::InputTick,
		engine::acs::schedule::ActorPipeline::ActorTickPrePhysics
	};
	static const string_view postAfter[] = {
		engine::physics::schedule::PhysicsPipeline::PhysicsTick, engine::acs::schedule::ActorPipeline::ActorTickPostPhysics,
		engine::scene::schedule::ScenePipeline::SceneUpdatePrePhysics
	};

	const auto prePhysics = _options.flags.unwrap == static_cast<u8>(engine::scene::SceneBroadcastFlagBits::ePrePhysics);

	return {
		.name = prePhysics ?
		string_view { engine::scene::schedule::ScenePipeline::SceneBroadcastPrePhysics } :
		string_view { engine::scene::schedule::ScenePipeline::SceneBroadcastPostPhysics },
		.reads = {},
		.writes = Writes,
		.after = prePhysics ? std::span<const string_view> { preAfter } : std::span<const string_view> { postAfter }
	};
}
