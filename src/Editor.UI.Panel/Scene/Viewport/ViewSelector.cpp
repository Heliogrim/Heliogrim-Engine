#include "ViewSelector.hpp"

#include "../Hierarchy/SceneLevels.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Core;
import Engine.Level;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	struct ViewChoices {
	public:
		ref<EditorUiModel> editor;
		SceneHierarchyClaim claim;
		sptr<Viewport> viewport;

		Vector<service::SceneCamera> cameras {};
		Vector<String> labels {};
		/* Zero is the free view, a camera follows at its index plus one. */
		u32 shown = 0u;
		u32 picks = 0u;
		bool throughCamera = false;

	public:
		[[nodiscard]] ref<const Vector<String>> readLabels();

		/* With the count of picks: a pick that shows nothing new still corrects the field. */
		[[nodiscard]] std::pair<u32, u32> readShown();

		[[nodiscard]] ref<const bool> readThroughCamera();

		void show(const u32 index_);
	};

	[[nodiscard]] bool isSame(ref<const engine::acs::ComponentKey> left_, ref<const engine::acs::ComponentKey> right_) noexcept;

	[[nodiscard]] sptr<Widget> makeCameraNotice(sptr<Viewport> viewport_);
}

sptr<uikit::HorizontalLayout> hg::editor::ui::makeViewSelector(
	ref<EditorUiModel> editor_,
	SceneHierarchyClaim claim_,
	sptr<Viewport> viewport_
) {
	const auto choices = make_sptr<ViewChoices>(editor_, ::hg::move(claim_), viewport_);
	auto dropdown = uikit::makeInputDropdown(Vector<String> { choices->readLabels() });

	// The labels first, the index counts in them
	auto labels = [choices]() -> ref<const Vector<String>> { return choices->readLabels(); };
	watch(
		*dropdown,
		"labels",
		poll(::hg::move(labels), PollRate::eHz4),
		[field = dropdown.get()](ref<const Vector<String>> labels_) { field->setLabels(labels_); }
	);
	auto shown = [choices] { return choices->readShown(); };
	watch(
		*dropdown,
		"shown",
		poll(::hg::move(shown), PollRate::eHz4),
		[field = dropdown.get()](ref<const std::pair<u32, u32>> shown_) { field->setValue(shown_.first); }
	);
	::hg::discard = dropdown->onInputChange(
		[choices, field = dropdown.get()](const auto&) {
			choices->show(field->value());
			return EventResponse::eHandled;
		}
	);

	auto through = [choices]() -> ref<const bool> { return choices->readThroughCamera(); };
	auto notice = uikit::makeShow(
		poll(::hg::move(through), PollRate::eHz4),
		[viewport = ::hg::move(viewport_)] { return makeCameraNotice(viewport); }
	);

	auto row = make_sptr<uikit::HorizontalLayout>();
	row->addChild(::hg::move(dropdown));
	row->addChild(::hg::move(notice));
	return row;
}

/**/

namespace {
	ref<const Vector<String>> ViewChoices::readLabels() {
		auto levels = Vector<ptr<engine::core::Level>> {};
		collectLevels(editor, levels);

		const auto collect = [this, &levels] {
			auto actors = Vector<ptr<Actor>> {};
			collectActors({ levels.data(), levels.size() }, actors);
			cameras = service::collectSceneCameras(std::span<const ptr<Actor>> { actors.data(), actors.size() });
		};

		// A busy level keeps the last list
		::hg::discard = readClaimed(claim, { levels.data(), levels.size() }, collect);

		labels.clear();
		labels.emplace_back("Free view");
		for (const auto& entry : cameras) {
			labels.emplace_back(entry.label);
		}
		return labels;
	}

	std::pair<u32, u32> ViewChoices::readShown() {
		shown = 0u;
		if (const auto active = viewport->activeCamera(); active != nullptr) {
			const auto key = ComponentRef<CameraComponent>::of(active);
			// The place in a key can be stale, uid and serial stay
			const auto at = std::ranges::find_if(
				cameras,
				[&key](ref<const service::SceneCamera> entry_) { return key.has_value() && isSame(entry_.camera.key(), key.value().key()); }
			);
			/* A camera that is not listed leaves the field empty. */
			shown = static_cast<u32>(at - cameras.begin()) + 1u;
		}
		return { shown, picks };
	}

	ref<const bool> ViewChoices::readThroughCamera() {
		throughCamera = viewport->activeCamera() != nullptr;
		return throughCamera;
	}

	void ViewChoices::show(const u32 index_) {
		++picks;
		if (index_ == 0u || index_ > cameras.size()) {
			viewport->lookFreely();
			return;
		}

		viewport->lookThrough(cameras[index_ - 1u].camera);
	}

	bool isSame(ref<const engine::acs::ComponentKey> left_, ref<const engine::acs::ComponentKey> right_) noexcept {
		return left_.actor == right_.actor && left_.serial == right_.serial;
	}

	sptr<Widget> makeCameraNotice(sptr<Viewport> viewport_) {
		auto text = make_sptr<uikit::Text>();
		text->setText("Flying is off");

		auto backText = make_sptr<uikit::Text>();
		backText->setText("Back to free view");
		auto back = uikit::makeButton(
			uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(backText) }
		);
		::hg::discard = back->onClick(
			[viewport = ::hg::move(viewport_)](const auto&) {
				viewport->lookFreely();
				return EventResponse::eHandled;
			}
		);

		auto row = make_sptr<uikit::HorizontalLayout>();
		row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
		row->addChild(::hg::move(text));
		row->addChild(::hg::move(back));
		return row;
	}
}
