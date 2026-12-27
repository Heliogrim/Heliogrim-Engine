#include "EditorSceneViewport.hpp"


using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

/**/

static void experimental_add_actor(math::Transform baseTransform_);

/**/

EventReply EditorSceneViewport::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (state().isFocus() && event_._down == true && event_._key == 'n') {

		markAsPending(true, true);
		return EventResponse::eConsumed;
	}

	return Viewport::invokeOnKeyDown(event_);
}

/**/

import Editor.Assets.Default;
import Editor.Core;
import Editor.UI.Main;
import Engine.ACS;
import Heliogrim;
import Heliogrim.Actors;

void experimental_add_actor(math::Transform baseTransform_) {

	/* Generate actor */

	auto session = GetSession();
	auto universe = GetUniverse(session);

	auto actor = CreateActor<StaticGeometryActor>();
	auto* const component = &actor->get<"geometry">();

	/* Configure components */

	const auto meshQuery = Heliogrim::assets().find<StaticGeometryAssetHandle>(editor::assets::meshes::default_sphere_guid);
	::hg::assertrt(meshQuery.flags & AssetDatabaseResultType::eSuccess);
	component->setStaticGeometry(meshQuery.value);

	const auto materialQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	::hg::assertrt(materialQuery.flags & AssetDatabaseResultType::eSuccess);
	component->setInstanceMaterial(0u, materialQuery.value);

	/**/

	auto root = actor->getRootComponent();
	auto next = root->getLocalTransform();
	next.setLocation(math::Location { baseTransform_.location() });
	root->setLocalTransform(next);

	/**/

	universe.addActor(std::move(actor));

	/**/

	const auto editorUi = static_cast<ptr<editor::EditorUI>>(
		editor::EditorEngine::getEngine()->getModules().getSubModule(editor::EditorUIDepKey)
	);
	editorUi->getEditorModel().scene.instance.next(universe.unwrap().get());
}
