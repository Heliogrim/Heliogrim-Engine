#include "EditorInit.hpp"

import Editor.Core;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Theme;
import Editor.UI.View;
import Editor.UI;
import Engine.ACS;
import Engine.Config;
import Engine.Core.Schedule;
import Engine.Core;
import Engine.Graphics.Core;
import Engine.Reflow.Components;
import Engine.Reflow.Uikit;
import Engine.Reflow;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

/**/

static void initDefaultUi(ref<editor::EditorUI> editorUi_, ref<const sptr<Window>> window_);

/**/

void editor::ui::initEditor(ref<EditorUI> editorUi_) {

	const auto& engine = *EditorEngine::getEngine();
	const auto editorSession = engine.getEditorSession();
	const auto editorUniverse = editorSession->getUniverseContext().getCurrentUniverse();

	/**/

	const auto window = WindowManager::get()->requestWindow(
		"Heliogrim Engine"sv,
		math::ivec2 { 1280, 720 },
		{},
		"Editor-Renderer"sv,
		editorUniverse->getScene()
	);

	initDefaultUi(editorUi_, window);

	/**/

	auto actor = CreateActor();
	auto uic = actor->addComponent<UIComponent>();

	uic->setWindow(window);
	GetUniverse(HeliogrimEditor::getEditorSession()).addActor(std::move(actor));

	/**/

	editorUi_.getEditorModel().scene.instance.next(GetUniverse().unwrap().get());
}

/**/

static void initDefaultUi(ref<editor::EditorUI> editorUi_, ref<const sptr<Window>> window_) {

	window_->setProviderThemes({ getEditorTheming().getBaseTheme().value() });

	/**/

	editorUi_._sceneEditorController = make_uptr<SceneEditorController>(
		editorUi_.getEditorModel(),
		editorUi_.getEditorServices()
	);
	editorUi_._sceneEditorController->setup();

	/**/

	auto& controller = *editorUi_._sceneEditorController;
	editorUi_._panelRegistry = make_uptr<PanelRegistry>();

	// The controllers own the tool panels; every make re-parents the same widget (after a close or a setTree).
	editorUi_._panelRegistry->add(
		// The make lambdas capture &controller: safe, as EditorUI::stop unmounts the shell before the controller is reset.
		PanelKind {
			.id = String { "editor.scene-hierarchy" }, .title = String { "Scene Hierarchy" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.sceneHierarchy->getView().main; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.scene-viewport" }, .title = String { "Viewport" }, .rendersScene = true, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller._view->viewport; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.properties" }, .title = String { "Properties" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.properties->getView().main; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.asset-browser" }, .title = String { "Asset Browser" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.assetBrowser->getView().main; },
			.saveState = {}
		}
	);

	/**/

	auto& queue = UiQueue::get();
	editorUi_._notificationCenter = make_sptr<uikit::NotificationCenter>(queue);
	editorUi_._shell = make_uptr<EditorShell>(
		*WindowManager::get(),
		*editorUi_._panelRegistry,
		*editorUi_._notificationCenter,
		queue,
		shellLayoutPath()
	);

	// The scene panels hold render targets that may only die on the Teardown stage.
	editorUi_._shell->setSceneRelease(
		[](mref<sptr<Widget>> widget_) {
			engine::scheduler::execOnStage(
				[w = ::hg::move(widget_)]() mutable { w.reset(); },
				engine::core::schedule::CorePipeline::Teardown
			);
		}
	);

	// TODO: Make Provider-Stack to footprint of layout/render ineffective provider widgets in sub-tree
	editorUi_._shell->setRootWrap(
		[](mref<sptr<Widget>> content_) -> sptr<Widget> {
			auto provider = make_sptr<InputBindingProvider>();
			provider->setContent(::hg::move(content_));
			return provider;
		}
	);

	editorUi_._shell->mount(window_);
	editorUi_._notificationHost = uikit::NotificationHost::mount(
		*WindowManager::get(),
		window_,
		*editorUi_._notificationCenter,
		queue
	);

	const auto basePath = readProjectBasePath(engine::Engine::getEngine()->getConfig());
	if (not basePath.has_value()) { ::hg::panic("Editor shell: the project base path is not configured."); }
	editorUi_._shell->switchProject(projectIdOf(*basePath));
}

/**/

Opt<std::filesystem::path> hg::editor::ui::readProjectBasePath(ref<const engine::Config> cfg_) {
	const auto text = cfg_.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalBasePath);
	if (not text.has_value() || not text->has_value()) { return {}; }

	auto path = engine::fs::Path::fromUtf8(text->value());
	if (not path.has_value()) { return {}; }
	return std::filesystem::path { static_cast<const std::filesystem::path&>(path.value()) };
}
