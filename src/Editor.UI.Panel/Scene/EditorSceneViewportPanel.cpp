#include "EditorSceneViewportPanel.hpp"

#include <Engine.Common/__macro.hpp>

import Editor.Core;
import Editor.UI;
import Engine.ACS;
import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Render;
import Engine.Graphics.Scene;
import Engine.Logging;
import Engine.Reflow.Uikit;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

EditorSceneViewportPanel::EditorSceneViewportPanel() :
	VerticalLayout() {}

static void configureCtrls(cref<sptr<uikit::HorizontalLayout>> parent_) {

	auto viewText = make_sptr<uikit::Text>();
	viewText->setText("View");
	auto viewButton = uikit::makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(viewText) });
	::hg::discard = viewButton->onClick(
		[]([[maybe_unused]] const auto&) {
			IM_CORE_INFO("View Button Clicked.");
			return EventResponse::eHandled;
		}
	);

	parent_->addChild(::hg::move(viewButton));

	/**/

	auto selectText = make_sptr<uikit::Text>();
	selectText->setText("Select");
	auto selectButton = uikit::makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(selectText) });
	::hg::discard = selectButton->onClick(
		[]([[maybe_unused]] const auto&) {
			IM_CORE_INFO("Select Button Clicked.");
			return EventResponse::eHandled;
		}
	);

	parent_->addChild(::hg::move(selectButton));

	/**/

	auto addText = make_sptr<uikit::Text>();
	addText->setText("Add");
	auto addButton = uikit::makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(addText) });
	::hg::discard = addButton->onClick(
		[]([[maybe_unused]] const auto&) {
			IM_CORE_INFO("Add Button Clicked.");
			return EventResponse::eHandled;
		}
	);

	parent_->addChild(::hg::move(addButton));

	/**/

	auto objectText = make_sptr<uikit::Text>();
	objectText->setText("Object");
	auto objectButton = uikit::makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(objectText) });
	::hg::discard = objectButton->onClick(
		[]([[maybe_unused]] const auto&) {
			IM_CORE_INFO("Object Button Clicked.");
			return EventResponse::eHandled;
		}
	);

	parent_->addChild(::hg::move(objectButton));
}

static void configureViewport(cref<sptr<uikit::HorizontalLayout>> parent_) {
	auto viewport = make_sptr<EditorSceneViewport>();
	// TODO: Handle Viewport UI Scaling
	//viewport->attr.width.setValue({ ReflowUnitType::eRelative, 1.F });
	//viewport->attr.height.setValue({ ReflowUnitType::eRelative, 1.F });
	viewport->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	viewport->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
	parent_->addChild(viewport);

	/**/

	auto session = HeliogrimEditor::getSession();
	auto universe = GetUniverse(session);
	auto camera = CreateActor<CameraActor>();
	camera->setLabel({ .text = "Editor Camera" });

	/**/

	auto root = camera->getRootComponent();
	auto next = root->getLocalTransform();
	next.setLocation(math::Location { 0.F, 0.F, -5.F });
	root->setLocalTransform(next);

	auto trackedActor = universe.addActor(::hg::move(camera));
	::hg::assertrt(trackedActor.has_value());

	/**/

	viewport->setViewportTarget("Editor-Viewport-Renderer"sv, universe, ::hg::move(trackedActor).value());
	viewport->rebuildView();

	/**/

	viewport->addResizeListener(
		[instance = viewport.get()](mref<smr<engine::graphics::Swapchain>> prev_, mref<smr<engine::graphics::Swapchain>> next_) {

			if (not instance->hasMountedRenderTarget()) {
				return;
			}

			auto* const manager = engine::Graphics::get()->getSceneManager();
			manager->transitionToTarget(::hg::move(prev_), ::hg::move(next_));
		}
	);

	/**/

	//auto viewportOverlay = make_sptr<Overlay>();
	auto viewOverBox = make_sptr<uikit::HorizontalLayout>();

	//parent_->addChild(viewportOverlay);
	/*viewportOverlay->setContent(viewOverBox);*/ {
		auto statsWrapper = make_sptr<uikit::VerticalLayout>();

		viewOverBox->addChild(statsWrapper);

		/**/

		auto sceneName = make_sptr<uikit::Text>(ReflowClassList { EditorUiComponentNames::viewportStat }, nullptr);
		sceneName->setText("Test Scene");

		statsWrapper->addChild(sceneName);

		auto sceneCalcTime = make_sptr<uikit::Text>(ReflowClassList { EditorUiComponentNames::viewportStat }, nullptr);
		sceneCalcTime->setText("<$ftime> ms");

		statsWrapper->addChild(sceneCalcTime);

		auto sceneFrames = make_sptr<uikit::Text>(ReflowClassList { EditorUiComponentNames::viewportStat }, nullptr);
		sceneFrames->setText("<$frames> FPS");

		statsWrapper->addChild(sceneFrames);
	}
}

sptr<EditorSceneViewportPanel> EditorSceneViewportPanel::make() {

	auto panel { std::shared_ptr<EditorSceneViewportPanel>(new EditorSceneViewportPanel()) };

	auto ctrls = make_sptr<uikit::HorizontalLayout>();
	ctrls->set<attr::BoxLayout::widthGrow>(1.F);
	ctrls->set<attr::BoxLayout::padding>(Padding { 4.F });

	auto wrapper = make_sptr<uikit::HorizontalLayout>();
	wrapper->set<attr::BoxLayout::widthGrow>(1.F);
	wrapper->set<attr::BoxLayout::heightGrow>(1.F);
	wrapper->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceAround);

	/**/

	configureCtrls(ctrls);
	configureViewport(wrapper);

	/**/

	auto ctrlCard = uikit::makeCard({ .children = ::hg::move(ctrls) });
	ctrlCard->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	/**/

	panel->addChild(::hg::move(ctrlCard));
	panel->addChild(wrapper);

	return panel;
}
