#include "SceneHierarchyController.hpp"

#include "SceneHierarchyModel.hpp"
#include "SceneHierarchyView.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Reflow;

using namespace hg::editor::ui;
using namespace hg;

SceneHierarchyController::SceneHierarchyController(
	ref<EditorUiModel> editor_
) :
	_editor(editor_),
	_model(),
	_view(),
	_sceneSubscribe(
		editor_.scene.instance.subscribe(
			[&](const auto& scene_) {
				if (_model != nullptr) {
					_model->regenerateTreeItems(scene_);
				}
			}
		)
	) {}

SceneHierarchyController::~SceneHierarchyController() {
	::hg::move(_sceneSubscribe).unsubscribe();
}

void SceneHierarchyController::setup(mref<SceneHierarchyOptions> options_) {
	_view = makeSceneHierarchyView(*this);
	_model = makeSceneHierarchyModel(*_view, ::hg::move(options_.service));
}

ref<const SceneHierarchyModel> SceneHierarchyController::getModel() const noexcept {
	return *_model;
}

ref<const SceneHierarchyView> SceneHierarchyController::getView() const noexcept {
	return *_view;
}

void SceneHierarchyController::onSelectionChange(std::span<service::SceneHierarchyEntry> selected_) {

	if (selected_.empty()) {
		_editor.scene.selected.set({});
		return;
	}

	const auto& first = selected_.front();
	if (first.value.is<nmpt<Actor>>()) {
		_editor.scene.selected.set(service::keyOf(first.value.as<nmpt<Actor>>()));

	} else if (first.value.is<nmpt<HierarchyComponent>>()) {
		_editor.scene.selected.set(service::keyOf(first.value.as<nmpt<HierarchyComponent>>()));
	}
}

UniquePtr<SceneHierarchyController> editor::ui::makeSceneHierarchy(SceneHierarchyOptions options_) {
	auto controller = make_uptr<SceneHierarchyController>(options_.editorUiModel);
	controller->setup(::hg::move(options_));
	return controller;
}
