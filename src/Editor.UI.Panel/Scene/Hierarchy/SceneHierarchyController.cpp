#include "SceneHierarchyController.hpp"

#include "SceneHierarchyList.hpp"
#include "SceneHierarchyView.hpp"

import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg;

SceneHierarchyController::SceneHierarchyController(ref<EditorUiModel> editor_) :
	_editor(editor_) {}

SceneHierarchyController::~SceneHierarchyController() {
	if (_view != nullptr) {
		_view->list->detach();
	}
}

void SceneHierarchyController::setup(mref<SceneHierarchyOptions> options_) {
	_model = make_uptr<SceneHierarchyModel>(_editor, ::hg::move(options_.claim));
	_view = makeSceneHierarchyView(*this);
}

ref<SceneHierarchyModel> SceneHierarchyController::getModel() noexcept {
	return *_model;
}

ref<const SceneHierarchyView> SceneHierarchyController::getView() const noexcept {
	return *_view;
}

ref<EditorUiModel> SceneHierarchyController::getEditorModel() const noexcept {
	return _editor;
}

ref<const engine::acs::ComponentKey> SceneHierarchyController::getSelected() const noexcept {
	return _editor.scene.selected.value();
}

void SceneHierarchyController::select(ref<const engine::acs::ComponentKey> key_) {
	_editor.scene.selected.set(key_);
}

UniquePtr<SceneHierarchyController> editor::ui::makeSceneHierarchy(SceneHierarchyOptions options_) {
	auto controller = make_uptr<SceneHierarchyController>(options_.editorUiModel);
	controller->setup(::hg::move(options_));
	return controller;
}
