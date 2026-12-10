#include "EditorUI.hpp"

#include "Module/EditorUI.hpp"

import Editor.Assets.Default;
import Editor.Boot;
import Editor.Core;
import Editor.UI;
import Editor.UI.Init;
import Editor.UI.Service;
import Editor.UI.Theme;
import Editor.UI.View;
import Engine.Assets;
import Engine.Assets.System;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core.Schedule;
import Engine.Graphics.Loader;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Resource;
import Engine.Scheduler;

using namespace hg::editor::ui;
using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

Opt<ref<editor::EditorUI>> editor::EditorUI::_cached = None;

editor::EditorUI::EditorUI(ref<EditorEngine> engine_) :
	SubModule(std::addressof(engine_)),
	_dependencies(
		{
			SubModuleDependency {
				EditorDepKey,
				SubModuleOrder::eSuccessor,
				true
			},
			// Stops before Reflow: the shell must be unmounted while windows and the router are alive.
			SubModuleDependency {
				ReflowDepKey,
				SubModuleOrder::eSuccessor,
				true
			}
		}
	),
	_uiModel(),
	_uiServices(),
	_sceneEditorController() {
	EditorUI::_cached = Some(*this);
}

editor::EditorUI::~EditorUI() {
	EditorUI::_cached = None;
}

Opt<ref<editor::EditorUI>> editor::EditorUI::getEditorUI() {
	return EditorUI::_cached;
}

engine::core::DependencyKey editor::EditorUI::moduleKey() const noexcept {
	return EditorUIDepKey;
}

cref<CompactSet<engine::core::SubModuleDependency>> editor::EditorUI::dependencies() const noexcept {
	return _dependencies;
}

void editor::EditorUI::setup() {

	auto reflowModule = _engine->getModules().getSubModule(ReflowDepKey);
	::hg::assertrt(reflowModule != nullptr);

	auto& reflow = static_cast<ref<Reflow>>(*reflowModule);
	setupEditorTheme(reflow.getTheming());

}

void editor::EditorUI::start() {

	AssetBrowserHelper::make();

	/**/

	_uiServices.assetBrowserService = make_sptr<service::AssetBrowserService>();
	_uiServices.contextService = make_sptr<service::ContextService>();
	_uiServices.inputService = make_sptr<service::InputService>();
	_uiServices.propertyService = make_sptr<service::PropertyService>();
	_uiServices.sceneHierarchyService = make_sptr<service::SceneHierarchyService>();

	/**/

	service::init_input_service(*_uiServices.inputService);
	service::initPropertyService(*_uiServices.propertyService);
	initEditor(*this);
}

void editor::EditorUI::stop() {

	// Teardown order: save and unmount the shell UI and drop the panels on the Teardown stage, then the queue, then the owners.
	if (_shell != nullptr) {
		// EditorEngine::stop runs the module stops on a scheduler task and stops the CorePipeline last, so the Teardown stage still advances here.
		auto unmounted = scheduler::Signal {};
		scheduler::execOnStage(
			[this, &unmounted] {
				unmountShellUi(*_shell, *_notificationHost);
				_sceneEditorController.reset();
				unmounted.set();
			},
			core::schedule::CorePipeline::Teardown
		);
		unmounted.wait();
	}

	_sceneEditorController.reset();

	reflow::UiQueue::get().clear();
	_shell.reset();
	_notificationHost.reset();
	_panelRegistry.reset();
	_notificationCenter.reset();

	_uiServices.sceneHierarchyService.reset();
	_uiServices.propertyService.reset();
	_uiServices.inputService.reset();
	_uiServices.contextService.reset();
	_uiServices.assetBrowserService.reset();

	AssetBrowserHelper::destroy();
}

void editor::EditorUI::destroy() {}

ref<EditorUiModel> editor::EditorUI::getEditorModel() noexcept {
	return _uiModel;
}

ref<const EditorUiModel> editor::EditorUI::getEditorModel() const noexcept {
	return _uiModel;
}

ref<const EditorUiServices> editor::EditorUI::getEditorServices() const noexcept {
	return _uiServices;
}

sptr<reflow::uikit::NotificationCenter> editor::EditorUI::notificationCenter() const noexcept {
	return _notificationCenter;
}

ref<const AssetGuid> editor::EditorUI::getDefaultFontGuid() const noexcept {
	return assets::font::default_font_guid;
}

nmpt<engine::assets::FontAsset> editor::EditorUI::getDefaultFont() const noexcept {

	auto registry = Assets::get()->getRegistry();
	auto asset = registry->findAssetByGuid(assets::font::default_font_guid);
	::hg::assertrt(asset != None);

	/**/

	// Problem: We have to move the parametrized loading behaviour into the consumption position instead of preloading the stuff.
	std::ignore = ResourceManager::get()->loader().load<
		engine::assets::FontAsset, engine::graphics::FontResource
	>(
		Cast<engine::assets::FontAsset>(asset->get()),
		engine::graphics::loader::FontLoadOptions {
			.ranges = { engine::reflow::BasicLatin, engine::reflow::Latin1Supplement },
			.glyphs = {},
			.fontSizes = { 12uL, 16uL, 24uL }
		}
	);

	return Cast<engine::assets::FontAsset>(asset->get());
}
