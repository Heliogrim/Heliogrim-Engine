#include "EditorInit.hpp"

import Editor.Core;
import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Theme;
import Editor.UI.View;
import Engine.ACS;
import Engine.Common;
import Engine.Config;
import Engine.Core;
import Engine.Core.Schedule;
import Engine.Graphics.Core;
import Engine.Platform;
import Engine.Reflow;
import Engine.Reflow.Components;
import Engine.Reflow.Uikit;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

/**/

static void initDefaultUi(ref<editor::EditorUI> editorUi_, ref<const sptr<Window>> window_);

static void destroyShellWindow(mref<sptr<Window>> window_, mref<sptr<uikit::DockArea>> area_);

/**/

void editor::ui::initEditor(ref<EditorUI> editorUi_) {

	// First, while nothing is subscribed: this task is not serialised with the flow stage.
	editorUi_.getEditorModel().scene.instance.set(GetUniverse().unwrap().get());

	const auto& engine = *EditorEngine::getEngine();
	const auto editorSession = engine.getEditorSession();
	const auto editorUniverse = editorSession->getUniverseContext().getCurrentUniverse();

	/**/

	const auto window = WindowManager::get()->requestWindow(
		"Heliogrim Engine"sv,
		math::ivec2 { 1280, 720 },
		engine::platform::WindowFrame::eCustom,
		{},
		"Editor-Renderer"sv,
		editorUniverse->getScene()
	);

	if (const auto native = window->nativeWindow(); native != nullptr) { native->setMinimumSize(math::ivec2 { 960, 480 }); }

	initDefaultUi(editorUi_, window);

	/**/

	auto actor = CreateActor();
	auto uic = actor->addComponent<UIComponent>();

	uic->setWindow(window);
	GetUniverse(HeliogrimEditor::getEditorSession()).addActor(std::move(actor));
}

/**/

Opt<std::filesystem::path> hg::editor::ui::readProjectBasePath(ref<const engine::Config> cfg_) {
	const auto text = cfg_.getTyped<Utf8String>(engine::cfg::ProjectConfigProperty::eLocalBasePath);
	if (not text.has_value() || not text->has_value()) {
		return {};
	}

	auto path = engine::fs::Path::fromUtf8(text->value());
	if (not path.has_value()) {
		return {};
	}

	return std::filesystem::path { static_cast<const std::filesystem::path&>(path.value()) };
}

/**/

static void initDefaultUi(ref<editor::EditorUI> editorUi_, ref<const sptr<Window>> window_) {

	window_->setProviderThemes({ getEditorTheming().getBaseTheme().value() });

	/**/

	const auto tooltips = make_sptr<uikit::TooltipService>();
	editorUi_._sceneEditorController = make_uptr<SceneEditorController>(
		editorUi_.getEditorModel(),
		editorUi_.getEditorServices()
	);
	editorUi_._sceneEditorController->setup(tooltips);

	/**/

	auto& controller = *editorUi_._sceneEditorController;
	editorUi_._panelRegistry = make_uptr<PanelRegistry>();

	// Docked panels fill their tab; the cards only take their desired size otherwise.
	for (const auto& card : { controller.sceneHierarchy->getView().main, controller.properties->getView().main, controller.assetBrowser->getView().main }) {
		card->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		card->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
	}

	// The controllers own the tool panels; every make re-parents the same widget (after a close or a setTree).
	editorUi_._panelRegistry->add(
		// The make lambdas capture &controller: safe, as EditorUI::stop unmounts the shell before the controller is reset.
		PanelKind {
			.id = String { "editor.scene-hierarchy" }, .title = String { "Scene Hierarchy" }, .icon = String { "panel.scene-hierarchy" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.sceneHierarchy->getView().main; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.cells" }, .title = String { "Cells" }, .icon = String { "panel.scene-hierarchy" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.cellView->getView().main; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.scene-viewport" }, .title = String { "Viewport" }, .icon = String { "panel.viewport" }, .rendersScene = true, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller._view->viewport; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.properties" }, .title = String { "Properties" }, .icon = String { "panel.properties" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.properties->getView().main; },
			.saveState = {}
		}
	);
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.asset-browser" }, .title = String { "Asset Browser" }, .icon = String { "panel.assets" }, .rendersScene = false, .tool = true,
			.make = [&controller](ref<const uikit::PanelId>, StringView) { return controller.assetBrowser->getView().main; },
			.saveState = {}
		}
	);

#ifdef _DEBUG
	// Reads the shell at make time: the shell is created below and outlives every panel.
	editorUi_._panelRegistry->add(
		PanelKind {
			.id = String { "editor.kit-gallery" },
			.title = String { "Kit gallery" },
			.icon = String {},
			.rendersScene = false,
			.tool = true,
			.make = [&editorUi_](ref<const uikit::PanelId>, StringView) {
				::hg::assertd(editorUi_._shell != nullptr);
				return makeKitGalleryPanel(editorUi_._shell->tooltips());
			},
			.saveState = {}
		}
	);
#endif

	/**/

	auto& queue = UiQueue::get();
	editorUi_._notificationCenter = make_sptr<uikit::NotificationCenter>(queue);
	editorUi_._shell = make_uptr<EditorShell>(
		*WindowManager::get(),
		*editorUi_._panelRegistry,
		*editorUi_._notificationCenter,
		queue,
		tooltips,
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

	// Secondary windows of torn-out panels; the shell hands both over unhooked and never destroys them itself.
	// No `.open` (and so no tear-out) until the engine draws and routes input per window (W43.15): the shell
	// keeps a single window and folds stored secondary windows into main.
	editorUi_._shell->setWindowFactory(
		ShellWindowFactory {
			.close = [](mref<sptr<Window>> window_, mref<sptr<uikit::DockArea>> area_) {
				// Close runs from an input handler: the destroy parks its fiber, so it goes to the Teardown stage.
				engine::scheduler::execOnStage(
					[w = ::hg::move(window_), a = ::hg::move(area_)]() mutable { destroyShellWindow(::hg::move(w), ::hg::move(a)); },
					engine::core::schedule::CorePipeline::Teardown
				);
			},
			.closeNow = [](mref<sptr<Window>> window_) { destroyShellWindow(::hg::move(window_), nullptr); }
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
	if (not basePath.has_value()) {
		::hg::panic("Editor shell: the project base path is not configured.");
	}

	editorUi_._shell->switchProject(projectIdOf(*basePath));
}

/**/

namespace {
	struct Entry {
		sptr<Window> window;
		ptr<engine::scheduler::Signal> done;
	};
}

static void destroyShellWindow(mref<sptr<Window>> window_, mref<sptr<uikit::DockArea>> area_) {
	area_.reset();

	// Destroying a window parks its fiber, so no lock may be held across it: entries queue under a spin lock and the first
	// caller drains them FIFO outside the lock. Every caller returns only once its own window is destroyed (signal waited outside the lock).
	static auto mtx = concurrent::SpinMutex {};
	static auto pending = Vector<Entry> {};
	static auto draining = false;

	auto done = engine::scheduler::Signal {};
	const auto drainer = withLock(
		mtx,
		[&] {
			pending.emplace_back(::hg::move(window_), &done);
			if (not draining) {
				draining = true;
				return true;
			}

			return false;
		}
	);

	while (drainer) {
		auto next = Entry {};
		const auto more = withLock(
			mtx,
			[&] {
				if (pending.empty()) {
					draining = false;
					return false;
				}

				next = ::hg::move(pending.front());
				pending.erase(pending.begin());
				return true;
			}
		);
		if (not more) {
			break;
		}

		if (const auto& wm = WindowManager::get()) {
			wm->destroyWindow(::hg::move(next.window));
		}

		next.done->set();
	}

	done.wait();
}
