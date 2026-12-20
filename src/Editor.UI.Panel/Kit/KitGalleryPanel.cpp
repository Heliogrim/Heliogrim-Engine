#include "KitGalleryPanel.hpp"

#include <Editor.UI.Theme/EditorTokens.hpp>

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	// shortcut: layouts do not resolve theme box rules, so the gaps read the tokens directly like the status footer.
	const auto galleryGap = editorTokens.size.islandGap;
	const auto galleryPadding = Padding { editorTokens.size.buttonPad };

	enum class GalleryState : u8 {
		eIdle,
		eHover,
		ePress,
		eFocus,
		eDisabled
	};

	[[nodiscard]] sptr<HorizontalLayout> makeRow();

	[[nodiscard]] sptr<Text> makeCaption(const StringView text_);

	template <typename Widget_>
	void applyState(ref<Widget_> widget_, const GalleryState state_);

	void addButtons(ref<VerticalLayout> section_);

	void addSegments(ref<VerticalLayout> section_);

	void addCheckboxes(ref<VerticalLayout> section_);

	void addToggles(ref<VerticalLayout> section_);

	void addLabels(ref<VerticalLayout> section_);

	void addNotices(ref<VerticalLayout> section_);

	void addTooltips(ref<VerticalLayout> section_, ref<TooltipService> tooltips_);

	[[nodiscard]] sptr<VerticalLayout> makeSection(const StringView title_);
}

/**/

sptr<Widget> editor::ui::makeKitGalleryPanel(ref<TooltipService> tooltips_) {
	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::BoxLayout::padding>(galleryPadding);
	column->set<attr::FlexLayout::rowGap>(galleryGap * 2.F);

	/**/

	auto buttons = makeSection("Buttons");
	addButtons(*buttons);
	column->addChild(::hg::move(buttons));

	auto segments = makeSection("Segment");
	addSegments(*segments);
	column->addChild(::hg::move(segments));

	auto checkboxes = makeSection("Checkbox");
	addCheckboxes(*checkboxes);
	column->addChild(::hg::move(checkboxes));

	auto toggles = makeSection("Toggle");
	addToggles(*toggles);
	column->addChild(::hg::move(toggles));

	auto labels = makeSection("Chip, badge, dot, kbd");
	addLabels(*labels);
	column->addChild(::hg::move(labels));

	auto notices = makeSection("Notice");
	addNotices(*notices);
	column->addChild(::hg::move(notices));

	auto tooltips = makeSection("Tooltip");
	addTooltips(*tooltips, tooltips_);
	column->addChild(::hg::move(tooltips));

	/**/

	auto scroll = make_sptr<VScrollBox>();
	scroll->set<attr::BoxLayout::widthGrow>(1.F);
	scroll->set<attr::BoxLayout::heightGrow>(1.F);
	scroll->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eRelative, 1.F });
	scroll->set<attr::BoxLayout::maxHeight>({ ReflowUnitType::eRelative, 1.F });
	scroll->addChild(::hg::move(column));

	// The island already draws the frame, so the card is a bare host without the themed background.
	auto card = make_sptr<Card>();
	card->set<attr::BoxLayout::widthGrow>(1.F);
	card->set<attr::BoxLayout::heightGrow>(1.F);
	card->addChild(::hg::move(scroll));

	return card;
}

/**/

namespace {
	sptr<HorizontalLayout> makeRow() {
		auto row = make_sptr<HorizontalLayout>();
		row->set<attr::FlexLayout::colGap>(galleryGap);
		row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

		return row;
	}

	sptr<Text> makeCaption(const StringView text_) {
		auto caption = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::kitGalleryCaption }, nullptr);
		caption->setText(String { text_ });

		return caption;
	}

	template <typename Widget_>
	void applyState(ref<Widget_> widget_, const GalleryState state_) {
		if (state_ == GalleryState::eDisabled) {
			widget_.setEnabled(false);

		} else if (state_ == GalleryState::eHover) {
			widget_.setStyleState(InteractiveStateFlagBits::eHover, true);

		} else if (state_ == GalleryState::ePress) {
			widget_.setStyleState(InteractiveStateFlagBits::ePress, true);

		} else if (state_ == GalleryState::eFocus) {
			widget_.setStyleState(InteractiveStateFlagBits::eFocus, true);
		}
	}

	void addButtons(ref<VerticalLayout> section_) {
		constexpr auto variants = std::array {
			std::pair { ButtonVariant::eSecondary, "Secondary" },
			std::pair { ButtonVariant::ePrimary, "Primary" },
			std::pair { ButtonVariant::eDestructive, "Destructive" },
			std::pair { ButtonVariant::eGhost, "Ghost" }
		};
		constexpr auto states = std::array {
			GalleryState::eIdle,
			GalleryState::eHover,
			GalleryState::ePress,
			GalleryState::eFocus,
			GalleryState::eDisabled
		};

		for (const auto& [variant, name] : variants) {
			for (const auto size : { ButtonSize::eDefault, ButtonSize::eSmall }) {
				auto row = makeRow();

				for (const auto state : states) {
					auto button = makeKitButton(KitButtonOptions { .variant = variant, .size = size, .label = name });
					applyState(*button, state);
					row->addChild(::hg::move(button));
				}

				section_.addChild(::hg::move(row));
			}
		}
	}

	void addSegments(ref<VerticalLayout> section_) {
		auto row = makeRow();

		for (const auto state : { GalleryState::eIdle, GalleryState::eFocus, GalleryState::eDisabled }) {
			auto group = makeSegmentGroup({ "One", "Two", "Three" }, 1u);
			applyState(*group, state);
			row->addChild(::hg::move(group));
		}

		section_.addChild(::hg::move(row));
	}

	void addCheckboxes(ref<VerticalLayout> section_) {
		for (const auto style : { CheckboxStyle::eLamp, CheckboxStyle::eTick }) {
			for (const auto check : { CheckState::eOff, CheckState::eOn, CheckState::eMixed }) {
				auto row = makeRow();

				for (const auto state : {
					     GalleryState::eIdle, GalleryState::eHover, GalleryState::ePress, GalleryState::eFocus, GalleryState::eDisabled
				     }) {
					auto box = makeCheckbox(style, "Label", check);
					applyState(*box, state);
					row->addChild(::hg::move(box));
				}

				section_.addChild(::hg::move(row));
			}
		}
	}

	void addToggles(ref<VerticalLayout> section_) {
		for (const auto on : { false, true }) {
			auto row = makeRow();

			for (const auto state : { GalleryState::eIdle, GalleryState::eHover, GalleryState::eFocus, GalleryState::eDisabled }) {
				auto toggle = makeToggle(on);
				applyState(*toggle, state);
				row->addChild(::hg::move(toggle));
			}

			section_.addChild(::hg::move(row));
		}
	}

	void addLabels(ref<VerticalLayout> section_) {
		constexpr auto tones = std::array { Tone::eNeutral, Tone::eBad, Tone::eWarn, Tone::eOk, Tone::eInfo };

		auto chips = makeRow();
		chips->addChild(makeChip("Off", false));
		chips->addChild(makeChip("On", true));
		section_.addChild(::hg::move(chips));

		auto badges = makeRow();
		auto dots = makeRow();
		for (const auto tone : tones) {
			badges->addChild(makeBadge("Badge", tone));
			dots->addChild(makeDot(tone));
		}

		section_.addChild(::hg::move(badges));
		section_.addChild(::hg::move(dots));

		auto kbd = makeRow();
		kbd->addChild(makeKbd("Ctrl"));
		kbd->addChild(makeKbd("K"));
		section_.addChild(::hg::move(kbd));
	}

	void addNotices(ref<VerticalLayout> section_) {
		constexpr auto text = "A notice wraps its text and grows in height with it.";

		section_.addChild(makeNotice(text, Tone::eWarn, makeIcon("kit.warn", UikitComponentNames::toastWarningIcon, section_)));
		section_.addChild(makeNotice(text, Tone::eBad));
		section_.addChild(makeNotice(text, Tone::eGrey));

		// The icon follows the states of the section, the notice itself has no state host to pass.
		section_.addChild(makeNotice(text, Tone::eInfo, makeIcon("kit.info", UikitComponentNames::toastInfoIcon, section_)));
	}

	void addTooltips(ref<VerticalLayout> section_, ref<TooltipService> tooltips_) {
		auto row = makeRow();
		row->addChild(makeTooltip(TooltipContent { .text = "Static tooltip", .kbd = "Ctrl+S" }));

		auto live = sptr<Widget> { makeKitButton(KitButtonOptions { .label = "Hover for a tooltip" }) };
		tooltips_.attach(live, TooltipContent { .text = "Live tooltip", .kbd = "F1" });
		row->addChild(::hg::move(live));

		section_.addChild(::hg::move(row));
	}

	sptr<VerticalLayout> makeSection(const StringView title_) {
		auto section = make_sptr<VerticalLayout>();
		section->set<attr::FlexLayout::rowGap>(galleryGap);
		section->addChild(makeCaption(title_));

		return section;
	}
}
