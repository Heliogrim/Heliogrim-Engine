#include "SpawnShapeActor.hpp"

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
	SpawnShapeActor::ShapeType shapeType_,
	ref<const math::Location> location_
);

static void despawnActorImpl(cref<ActorRef<>> actorRef_);

/**/

SpawnShapeActor::SpawnShapeActor(ShapeType shapeType_, mref<math::Location> location_) :
	DelegateAction(
		[this, shapeType_, location_] {
			_actorRef = spawnActorImpl(shapeType_, location_);
		},
		[this] {
			if (_actorRef != None) {
				despawnActorImpl(*std::exchange(_actorRef, None));
			}
		}
	) {}

SpawnShapeActor::~SpawnShapeActor() = default;

void SpawnShapeActor::claims(ref<Vector<ActionClaim>> out_) const {
	// Spawn targets the universe's root level (see Universe::addActor).
	auto session = GetSession();
	const auto level = GetUniverse(session).unwrap()->getRootLevel();
	if (level != nullptr) {
		out_.push_back(ActionClaim { reinterpret_cast<std::uintptr_t>(level.get()), ResourceAccessMode::eReadWrite });
	}
}

/**/

Opt<ActorRef<>> spawnActorImpl(SpawnShapeActor::ShapeType shapeType_, ref<const math::Location> location_) {

	/* Generate actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	const auto materialQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	::hg::assertrt(materialQuery.flags & AssetDatabaseResultType::eSuccess);

	auto volatileActor = [&]() -> VolatileActor<> {
		if (shapeType_ == SpawnShapeActor::ShapeType::eBox) {
			auto boxActor = CreateActor<BoxShapeGeometryActor>();
			boxActor->get<"geometry">().setInstanceMaterial(materialQuery.value);
			return VolatileActor<> { ::hg::move(boxActor) };

		} else if (shapeType_ == SpawnShapeActor::ShapeType::eSphere) {
			auto sphereActor = CreateActor<SphereShapeGeometryActor>();
			sphereActor->get<"geometry">().setInstanceMaterial(materialQuery.value);
			return VolatileActor<> { ::hg::move(sphereActor) };

		} else {
			std::unreachable();
		}
	}();

	/**/

	auto root = volatileActor->getRootComponent();
	auto next = root->getLocalTransform();
	next.setLocation(math::Location { location_ });
	root->setLocalTransform(next);

	auto actorRef = universe.addActor(::hg::move(volatileActor));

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
