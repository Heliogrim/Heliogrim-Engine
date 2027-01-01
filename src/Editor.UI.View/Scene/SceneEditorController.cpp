#include "SceneEditorController.hpp"

#include "SceneEditorView.hpp"

import Editor.Action;
import Editor.UI.Main;
import Editor.UI.Panel;
import Engine.Core;
import std;

using namespace hg::editor::ui;
using namespace hg;

SceneEditorController::SceneEditorController(ref<EditorUiModel> editorModel_, ref<const EditorUiServices> editorServices_) :
	_editorModel(editorModel_),
	_editorServices(editorServices_) {}

SceneEditorController::~SceneEditorController() {}

void SceneEditorController::setup(ref<const sptr<engine::reflow::uikit::TooltipService>> tooltips_) {

	assetBrowser = makeAssetBrowser({ .service = _editorServices.assetBrowserService, .basePath = fs::Path {}, .initialPath = None });
	properties = makeProperty(
		{ .editorUiModel = _editorModel, .service = _editorServices.propertyService, .tooltips = tooltips_ }
	);

	const auto manager = static_cast<ptr<editor::ActionManager>>(
		engine::Engine::getEngine()->getModules().getSubModule(editor::ActionDepKey)
	);
	auto claim = SceneHierarchyClaim {};
	if (manager != nullptr) {
		claim = [manager](const std::uintptr_t key_, FnRef<void()> read_) { return manager->tryRead(key_, read_); };
	}

	sceneHierarchy = makeSceneHierarchy({ .editorUiModel = _editorModel, .claim = claim });
	cellView = makeCellView({ .editorUiModel = _editorModel });

	/**/

	_view = makeSceneEditorView({ .editorUiModel = _editorModel, .claim = ::hg::move(claim) });
}
