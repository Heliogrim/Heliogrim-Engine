#include "SceneHierarchyView.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>

#include "SceneHierarchyController.hpp"
#include "SceneHierarchyList.hpp"

import Editor.Action;
import Editor.Assets.Default;
import Editor.Scene.Actions;
import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Core;
import Engine.Level;
import Engine.Physics.Components;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	[[nodiscard]] String labelOf(ref<const service::SceneHierarchyRow> row_);

	[[nodiscard]] sptr<Widget> makeRow(
		ptr<EditorUiModel> editor_,
		sptr<engine::reflow::Signal<service::SceneHierarchyRow>> row_
	);

	/**/

	void generateSceneActions(
		ref<MenuBuilder> builder_,
		ref<const Variant<nmpt<engine::core::Universe>, nmpt<engine::core::Level>, nmpt<Actor>>> scene_
	);

	void generateActorActions(ref<MenuBuilder> builder_, ptr<EditorUiModel> editor_, engine::acs::ComponentKey key_);
}

/**/

SceneHierarchyView::SceneHierarchyView(SharedPtr<uikit::Card> main_, sptr<SceneHierarchyList> list_) :
	main(::hg::move(main_)),
	list(::hg::move(list_)) {}

UniquePtr<SceneHierarchyView> editor::ui::makeSceneHierarchyView(ref<SceneHierarchyController> controller_) {

	auto header = make_sptr<uikit::HorizontalLayout>();

	/**/

	const auto editor = std::addressof(controller_.getEditorModel());

	auto list = make_sptr<SceneHierarchyList>(controller_, controller_.getModel().rows());
	list->set<attr::BoxLayout::widthGrow>(1.F);
	list->set<attr::BoxLayout::heightGrow>(1.F);
	uikit::bindChildren(
		*list,
		list->source(),
		[editor](ref<const service::SceneHierarchyKey>, sptr<engine::reflow::Signal<service::SceneHierarchyRow>> row_) {
			return makeRow(editor, ::hg::move(row_));
		}
	);

	const auto contentStack = make_sptr<uikit::Stack>();
	const auto contentBg = make_sptr<uikit::Paint>(ReflowClassList { "[SceneHierarchy]"sv }, nullptr);
	contentStack->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	contentStack->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
	contentStack->getLayoutAttributes().update<attr::BoxLayout::padding>(Padding { 8.F });
	contentStack->addChild(::hg::move(contentBg));
	contentStack->addChild(clone(list));

	/**/

	auto wrapper = make_sptr<uikit::VerticalLayout>();

	wrapper->set<attr::BoxLayout::widthGrow>(1.F);
	wrapper->set<attr::BoxLayout::heightGrow>(1.F);

	wrapper->addChild(::hg::move(header));
	wrapper->addChild(::hg::move(contentStack));

	auto ctxMenu = make_sptr<ContextMenuProvider>();
	ctxMenu->setContent(::hg::move(wrapper));
	ctxMenu->onContextMenu(
		[editor](ref<const ContextMenuEvent> event_) {
			generateSceneActions(event_.builder, editor->scene.instance.value());
			return EventResponse::eHandled;
		}
	);

	// The island already draws the frame, so the card is a bare host without the themed background.
	auto card = make_sptr<uikit::Card>();
	card->addChild(::hg::move(ctxMenu));

	return make_uptr<SceneHierarchyView>(
		::hg::move(card),
		::hg::move(list)
	);
}

/**/

namespace {
	String labelOf(ref<const service::SceneHierarchyRow> row_) {
		return row_.label;
	}

	sptr<Widget> makeRow(ptr<EditorUiModel> editor_, sptr<engine::reflow::Signal<service::SceneHierarchyRow>> row_) {

		auto text = make_sptr<uikit::Text>();
		text->setText(row_->value().label);
		bindSlot<attr::TextData::text>(*text, row_->source() | map(&labelOf));

		auto item = make_sptr<TreeItem>();
		item->getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eMiddleLeft);
		item->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		item->addChild(uikit::makeStateSurface(uikit::UikitComponentNames::treeRow));
		item->addChild(::hg::move(text));

		/* The watches are owned by the row and die with it, so the raw pointer is safe. */
		watch(
			*item,
			"level",
			row_->source(),
			[item = item.get()](ref<const service::SceneHierarchyRow> value_) { item->setLevel(static_cast<u32>(value_.depth)); }
		);
		watch(
			*item,
			"selected",
			row_->source(),
			[item = item.get()](ref<const service::SceneHierarchyRow> value_) { item->setSelected(value_.selected); }
		);

		auto menu = make_sptr<ContextMenuProvider>();
		menu->setContent(::hg::move(item));
		menu->onContextMenu(
			[editor = editor_, row = ::hg::move(row_)](ref<const ContextMenuEvent> event_) {
				/* A component row has no menu of its own, the one of the scene opens. */
				if (row->value().depth != 0u) {
					return EventResponse::eUnhandled;
				}

				generateActorActions(event_.builder, editor, row->value().key);
				return EventResponse::eHandled;
			}
		);

		return menu;
	}

	/**/

	void generateSceneActions(
		ref<MenuBuilder> builder_,
		ref<const Variant<nmpt<engine::core::Universe>, nmpt<engine::core::Level>, nmpt<Actor>>> scene_
	) {
		auto subjectTitle = StringView { "Universe"sv };
		if (scene_.is<nmpt<engine::core::Level>>()) {
			subjectTitle = "Level"sv;
		} else if (scene_.is<nmpt<Actor>>()) {
			subjectTitle = "Root Actor"sv;
		}

		auto addItem = builder_.addItem("AddToScene"sv);
		addItem.setPrecedence(20u);
		addItem.setTitle(std::format(R"(Add to {})", subjectTitle));

		auto subAddItemSearch = addItem.addSubItem("AddToScene::Search"sv);
		subAddItemSearch.setTitle("Search"sv);
		auto subAddItemEmpty = addItem.addSubItem("AddToScene::Empty"sv);
		subAddItemEmpty.setTitle("Empty"sv);
		auto subAddItemGeometry = addItem.addSubItem("AddToScene::Geometry"sv);
		subAddItemGeometry.setTitle("Geometry"sv);
		auto subAddItemEffect = addItem.addSubItem("AddToScene::Effect"sv);
		subAddItemEffect.setTitle("Effect"sv);
		auto subAddItemLight = addItem.addSubItem("AddToScene::Light"sv);
		subAddItemLight.setTitle("Light"sv);
		auto subAddItemAudio = addItem.addSubItem("AddToScene::Audio"sv);
		subAddItemAudio.setTitle("Audio"sv);

		/**/

		auto addCubeItem = subAddItemGeometry.addSubItem("AddToScene::Geometry::Cube"sv);
		addCubeItem.setTitle("Cube"sv);
		addCubeItem.setAction(
			[] {
				editor::applyDeferred(
					Arci<editor::scene::actions::SpawnGeometryActor>::create(
						**editor::assets::meshes::get_default_cube(),
						math::Location {}
					).into<editor::Action>()
				);
				return true;
			}
		);

		auto addSphereItem = subAddItemGeometry.addSubItem("AddToScene::Geometry::Sphere"sv);
		addSphereItem.setTitle("Sphere"sv);
		addSphereItem.setAction(
			[] {
				editor::applyDeferred(
					Arci<editor::scene::actions::SpawnGeometryActor>::create(
						**editor::assets::meshes::get_default_sphere(),
						math::Location {}
					).into<editor::Action>()
				);
				return true;
			}
		);

		/**/

		auto addDirLightItem = subAddItemLight.addSubItem("AddToScene::Light::Directional"sv);
		addDirLightItem.setTitle("Directional Light"sv);
		addDirLightItem.setAction(
			[] {
				editor::applyDeferred(
					Arci<editor::scene::actions::SpawnLightActor>::create(
						math::Location {},
						editor::scene::actions::SpawnDirectionalLightActorOptions {}
					).into<editor::Action>()
				);
				return true;
			}
		);
	}

	void generateActorActions(ref<MenuBuilder> builder_, ptr<EditorUiModel> editor_, engine::acs::ComponentKey key_) {
		auto addItem = builder_.addItem("AddToActor"sv);
		addItem.setPrecedence(10u);
		addItem.setTitle("Add to Actor"sv);

		auto subAddItemPhysics = addItem.addSubItem("AddToActor::Physics"sv);
		subAddItemPhysics.setTitle("Physics"sv);

		auto addBoxShapeCollision = subAddItemPhysics.addSubItem("AddToActor::Physics::BoxShapeCollision"sv);
		addBoxShapeCollision.setTitle("Box Shape Collision"sv);
		addBoxShapeCollision.setAction(
			[key_] {
				const auto actor = service::resolveActor(key_);
				if (actor == nullptr) {
					return true;
				}

				auto root = actor->getRootComponent();
				actor->addComponent<BoxShapeCollisionComponent>({ .autoRegister = true, .parent = root });
				return true;
			}
		);

		auto addSphereShapeCollision = subAddItemPhysics.addSubItem("AddToActor::Physics::SphereShapeCollision"sv);
		addSphereShapeCollision.setTitle("Sphere Shape Collision"sv);
		addSphereShapeCollision.setAction(
			[key_] {
				const auto actor = service::resolveActor(key_);
				if (actor == nullptr) {
					return true;
				}

				auto root = actor->getRootComponent();
				actor->addComponent<SphereShapeCollisionComponent>({ .autoRegister = true, .parent = root });
				return true;
			}
		);

		auto copyItem = builder_.addItem("CopyActor"sv);
		copyItem.setTitle("Copy"sv);

		auto pasteItem = builder_.addItem("PasteToActor"sv);
		pasteItem.setTitle("Paste"sv);

		auto renameItem = builder_.addItem("RenameActor"sv);
		renameItem.setTitle("Rename"sv).setIcon("menu.rename"sv);

		auto duplicateItem = builder_.addItem("DuplicateActor"sv);
		duplicateItem.setTitle("Duplicate"sv).setIcon("menu.duplicate"sv);

		/**/

		auto saveAsItem = builder_.addItem("SaveActorAs"sv);
		saveAsItem.setTitle("Save As"sv);
		saveAsItem.setSpacer(true, false);

		/**/

		auto cutItem = builder_.addItem("CutActor"sv);
		cutItem.setTitle("Cut"sv);
		cutItem.setSpacer(true, false);

		auto deleteItem = builder_.addItem("RemoveActor"sv);
		deleteItem.setTitle("Remove"sv).setIcon("menu.delete"sv);
		deleteItem.setDestructive(true);
		deleteItem.setAction(
			[editor_, key_]() {
				const auto actor = service::resolveActor(key_);
				if (actor == nullptr) {
					return true;
				}

				const auto& sceneInstance = editor_->scene.instance.value();
				::hg::assertd(not sceneInstance.is<nmpt<Actor>>());

				/* The actor itself or one of its components. */
				auto& selected = editor_->scene.selected;
				if (selected.value().actor == key_.actor) {
					selected.set({});
				}

				if (sceneInstance.is<nmpt<engine::core::Universe>>()) {
					const auto universe = sceneInstance.as<nmpt<engine::core::Universe>>();
					if (universe != nullptr && actor->getUniverse().address() == universe.get()) {
						actor->getLevel()->destroyActor(actor);
					}

				} else if (sceneInstance.is<nmpt<engine::core::Level>>()) {
					const auto level = sceneInstance.as<nmpt<engine::core::Level>>();
					if (level != nullptr && actor->getLevel().address() == level.get()) {
						level->destroyActor(actor);
					}
				}

				return true;
			}
		);
	}
}
