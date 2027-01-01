#include "SceneEditorView.hpp"

#include "SceneEditorController.hpp"

import Editor.UI.Main;
import Editor.UI.Panel;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

UniquePtr<SceneEditorView> editor::ui::makeSceneEditorView(EditorSceneViewportPanelOptions options_) {
	// Layout and docking belong to the EditorShell; this only builds the panel that has no controller.
	auto viewport = EditorSceneViewportPanel::make(::hg::move(options_));
	viewport->set<attr::BoxLayout::widthGrow>(1.F);
	viewport->set<attr::BoxLayout::heightGrow>(1.F);

	return make_uptr<SceneEditorView>(::hg::move(viewport));
}
