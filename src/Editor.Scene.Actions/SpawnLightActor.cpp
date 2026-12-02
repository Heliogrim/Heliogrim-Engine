#include "SpawnLightActor.hpp"

import Editor.Core;
import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Heliogrim;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

[[nodiscard]] static Opt<ActorGuid> spawnLightActorImpl(
	ref<const math::Location> location_,
	ref<const SpawnLightActorOptions> options_
);

static void despawnLightActorImpl(mref<ActorGuid> actorGuid_);

/**/

SpawnLightActor::SpawnLightActor(mref<math::Location> location_, mref<SpawnLightActorOptions> options_) :
	DelegateAction(
		[this, location_, options_] {
			_actorGuid = spawnLightActorImpl(location_, options_);
		},
		[this] {
			if (_actorGuid != None) {
				despawnLightActorImpl(*std::exchange(_actorGuid, None));
			}
		}
	) {}

SpawnLightActor::~SpawnLightActor() = default;

void SpawnLightActor::claims(ref<Vector<ActionClaim>> out_) const {
	// Spawn targets the universe's root level (see Universe::addActor).
	auto session = GetSession();
	const auto level = GetUniverse(session).unwrap()->getRootLevel();
	if (level != nullptr) {
		out_.emplace_back(ActionClaim { reinterpret_cast<std::uintptr_t>(level.get()), ResourceAccessMode::eReadWrite });
	}
}

/**/

Opt<ActorGuid> spawnLightActorImpl(ref<const math::Location> location_, ref<const SpawnLightActorOptions> options_) {

	::hg::assertrt(options_.is<SpawnDirectionalLightActorOptions>());
	const auto& options = options_.as<SpawnDirectionalLightActorOptions>();

	/* Generate Actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto volatileActor = CreateActor();
	auto component = volatileActor->addComponent<DirectionalLightComponent>();

	/* Configure Components */

	component->_luminance = options.luminance;
	component->_direction = options.direction;

	volatileActor->getRootComponent()->getLocalTransform().location() = location_;
	const auto guid = volatileActor->guid();
	static_cast<void>(universe.addActor(::hg::move(volatileActor)));

	/**/

	auto* const editorUi = static_cast<editor::EditorUI*>(
		editor::EditorEngine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey).get()
	);
	editorUi->getEditorModel().scene.instance.next(universe.unwrap().get());

	/**/

	return Some(guid);
}

void despawnLightActorImpl(mref<ActorGuid> actorGuid_) {

	/* Generate Actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto* actor = engine::ActorModule::get()->getRegistry()->getOrCreateActorPool<Actor>()->get(actorGuid_);
	universe.destroyActor(::hg::move(actor));

	/**/

	auto* const editorUi = static_cast<editor::EditorUI*>(
		editor::EditorEngine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey).get()
	);
	editorUi->getEditorModel().scene.instance.next(universe.unwrap().get());
}
