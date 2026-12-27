#include "SpawnGeometryActor.hpp"

import Editor.Assets.Default;
import Editor.Core;
import Editor.UI.Main;
import Engine.ACS;
import Engine.Assets.Database;
import Engine.Common;
import Engine.Core;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

[[nodiscard]] static Opt<ActorRef<>> spawnActorImpl(
	TypedAssetGuid<engine::assets::StaticGeometry> assetGuid_,
	ref<const math::Location> location_
);

static void despawnActorImpl(cref<ActorRef<>> actorRef_);

/**/

SpawnGeometryActor::SpawnGeometryActor(TypedAssetGuid<engine::assets::StaticGeometry> assetGuid_, mref<math::Location> location_) :
	DelegateAction(
		[this, assetGuid_, location_] { _actorRef = spawnActorImpl(assetGuid_, location_); },
		[this] {
			if (_actorRef != None) {
				despawnActorImpl(*std::exchange(_actorRef, None));
			}
		}
	) {}

SpawnGeometryActor::~SpawnGeometryActor() = default;

void SpawnGeometryActor::claims(ref<Vector<ActionClaim>> out_) const {
	// Spawn targets the universe's root level (see Universe::addActor).
	auto session = GetSession();
	const auto level = GetUniverse(session).unwrap()->getRootLevel();
	if (level != nullptr) {
		out_.emplace_back(ActionClaim { reinterpret_cast<std::uintptr_t>(level.get()), ResourceAccessMode::eReadWrite });
	}
}

/**/

Opt<ActorRef<>> spawnActorImpl(TypedAssetGuid<engine::assets::StaticGeometry> assetGuid_, ref<const math::Location> location_) {

	/* Generate actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto volatileActor = CreateActor<StaticGeometryActor>();
	auto* const component = &volatileActor->get<"geometry">();

	/* Configure components */

	const auto meshQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(assetGuid_);
	::hg::assertrt(meshQuery.flags & AssetDatabaseResultType::eSuccess);
	component->setStaticGeometry(meshQuery.value);

	const auto materialQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	::hg::assertrt(materialQuery.flags & AssetDatabaseResultType::eSuccess);
	component->setInstanceMaterial(0u, materialQuery.value);

	/**/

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

void despawnActorImpl(cref<ActorRef<>> actorRef_) {

	/* Generate actor */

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
