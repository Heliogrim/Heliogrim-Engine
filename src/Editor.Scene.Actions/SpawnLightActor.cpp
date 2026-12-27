#include "SpawnLightActor.hpp"

import Editor.Core;
import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

[[nodiscard]] static Opt<ActorRef<>> spawnLightActorImpl(
	ref<const math::Location> location_,
	ref<const SpawnLightActorOptions> options_
);

static void despawnLightActorImpl(ref<const ActorRef<>> actorRef_);

/**/

SpawnLightActor::SpawnLightActor(mref<math::Location> location_, mref<SpawnLightActorOptions> options_) :
	DelegateAction(
		[this, location_, options_] {
			_actorRef = spawnLightActorImpl(location_, options_);
		},
		[this] {
			if (_actorRef != None) {
				despawnLightActorImpl(*std::exchange(_actorRef, None));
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

Opt<ActorRef<>> spawnLightActorImpl(ref<const math::Location> location_, ref<const SpawnLightActorOptions> options_) {

	::hg::assertrt(options_.is<SpawnDirectionalLightActorOptions>());
	const auto& options = options_.as<SpawnDirectionalLightActorOptions>();

	/* Generate Actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto volatileActor = CreateActor();
	auto component = volatileActor->addComponent<DirectionalLightComponent>();

	/* Configure Components */

	component->setLuminance(options.luminance);
	component->setDirection(options.direction);

	auto root = volatileActor->getRootComponent();
	auto next = root->getLocalTransform();
	next.setLocation(math::Location { location_ });
	root->setLocalTransform(next);

	auto actorRef = universe.addActor(VolatileActor<> { ::hg::move(volatileActor) });

	/**/

	const auto editorUi = static_cast<ptr<editor::EditorUI>>(
		editor::EditorEngine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey)
	);
	editorUi->getEditorModel().scene.instance.next(universe.unwrap().get());

	/**/

	return actorRef;
}

void despawnLightActorImpl(ref<const ActorRef<>> actorRef_) {

	/* Generate Actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto actor = actorRef_.get();
	if (actor == None) {
		return;
	}
	universe.destroyActor(std::addressof(actor.value()));

	/**/

	const auto editorUi = static_cast<ptr<editor::EditorUI>>(
		editor::EditorEngine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey)
	);
	editorUi->getEditorModel().scene.instance.next(universe.unwrap().get());
}
