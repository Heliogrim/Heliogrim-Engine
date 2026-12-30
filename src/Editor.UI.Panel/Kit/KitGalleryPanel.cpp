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
	constexpr auto galleryFieldWidth = 160.F;
	constexpr auto galleryTextFieldWidth = 120.F;
	constexpr auto galleryFormWidth = 376.F;
	const auto galleryPadding = Padding { editorTokens.size.buttonPad };

	enum class GalleryState : u8 {
		eIdle,
		eHover,
		ePress,
		eFocus,
		eDisabled
	};

	enum class RowState : u8 {
		eDefault,
		eMixed,
		eNoValue,
		eDisabled,
		eReadOnly
	};

	[[nodiscard]] sptr<HorizontalLayout> makeRow();

	[[nodiscard]] sptr<Text> makeCaption(const StringView text_);

	template <typename Widget_>
	void applyState(ref<Widget_> widget_, const GalleryState state_);

	template <typename Input_>
	void setFieldWidth(ref<Input_> input_, const f32 width_);

	void addButtons(ref<VerticalLayout> section_);

	void addSegments(ref<VerticalLayout> section_);

	void addCheckboxes(ref<VerticalLayout> section_);

	void addToggles(ref<VerticalLayout> section_);

	void addLabels(ref<VerticalLayout> section_);

	void addNotices(ref<VerticalLayout> section_);

	void addTooltips(ref<VerticalLayout> section_, ref<TooltipService> tooltips_);

	void applyRowState(auto& input_, const RowState state_);

	sptr<FieldRow> makeFormRow(const StringView label_, const sptr<InputBase>& input_, sptr<Widget> control_);

	Vector<sptr<FieldRow>> addInputRows(VerticalLayout& section_, const RowState state_);

	void addCodeLink(VerticalLayout& section_);

	void addLockedRows(VerticalLayout& section_, ref<TooltipService> tooltips_);

	void addRejected(VerticalLayout& section_);

	void addContextMenu(VerticalLayout& section_);

	void addFields(ref<VerticalLayout> section_);

	[[nodiscard]] sptr<VerticalLayout> makeGallerySection(const StringView title_);
}

/**/

sptr<Widget> editor::ui::makeKitGalleryPanel(ref<TooltipService> tooltips_) {
	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::BoxLayout::padding>(galleryPadding);
	column->set<attr::FlexLayout::rowGap>(galleryGap * 2.F);

	/**/

	auto buttons = makeGallerySection("Buttons");
	addButtons(*buttons);
	column->addChild(::hg::move(buttons));

	auto segments = makeGallerySection("Segment");
	addSegments(*segments);
	column->addChild(::hg::move(segments));

	auto checkboxes = makeGallerySection("Checkbox");
	addCheckboxes(*checkboxes);
	column->addChild(::hg::move(checkboxes));

	auto toggles = makeGallerySection("Toggle");
	addToggles(*toggles);
	column->addChild(::hg::move(toggles));

	auto labels = makeGallerySection("Chip, badge, dot, kbd");
	addLabels(*labels);
	column->addChild(::hg::move(labels));

	auto notices = makeGallerySection("Notice");
	addNotices(*notices);
	column->addChild(::hg::move(notices));

	auto tooltips = makeGallerySection("Tooltip");
	addTooltips(*tooltips, tooltips_);
	column->addChild(::hg::move(tooltips));

	auto fields = makeGallerySection("Field states");
	addFields(*fields);
	column->addChild(::hg::move(fields));

	auto form = makeGallerySection("Form rows");
	addInputRows(*form, RowState::eDefault);
	addCodeLink(*form);
	column->addChild(::hg::move(form));

	auto mixed = makeGallerySection("Mixed");
	addInputRows(*mixed, RowState::eMixed);
	column->addChild(::hg::move(mixed));

	auto missing = makeGallerySection("No value");
	addInputRows(*missing, RowState::eNoValue);
	column->addChild(::hg::move(missing));

	auto locked = makeGallerySection("Disabled and read-only");
	addLockedRows(*locked, tooltips_);
	column->addChild(::hg::move(locked));

	auto rejected = makeGallerySection("Rejected entry");
	addRejected(*rejected);
	column->addChild(::hg::move(rejected));

	auto contextMenu = makeGallerySection("Context menu");
	addContextMenu(*contextMenu);
	column->addChild(::hg::move(contextMenu));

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
			// Inputs have no setEnabled.
			if constexpr (requires { widget_.disable(); }) {
				widget_.disable();

			} else {
				widget_.setEnabled(false);
			}

		} else if (state_ == GalleryState::eHover) {
			widget_.setStyleState(InteractiveStateFlagBits::eHover, true);

		} else if (state_ == GalleryState::ePress) {
			widget_.setStyleState(InteractiveStateFlagBits::ePress, true);

		} else if (state_ == GalleryState::eFocus) {
			widget_.setStyleState(InteractiveStateFlagBits::eFocus, true);
		}
	}

	template <typename Input_>
	void setFieldWidth(ref<Input_> input_, const f32 width_) {
		const auto host = input_.getContent();
		host->template set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
		host->template set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width_ });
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

	void addFields(ref<VerticalLayout> section_) {
		const auto makeNumber = [] {
			auto field = makeInputFloat("m");
			field->setValue(0.45);
			setFieldWidth(*field, galleryFieldWidth);

			return field;
		};

		auto states = makeRow();
		for (const auto state : { GalleryState::eIdle, GalleryState::eHover, GalleryState::eFocus, GalleryState::eDisabled }) {
			auto field = makeNumber();
			applyState(*field, state);
			states->addChild(::hg::move(field));
		}

		section_.addChild(::hg::move(states));

		/**/

		auto invalid = makeNumber();
		invalid->setEditText("1.2.3");

		auto clamped = makeNumber();
		clamped->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 0., 1. });
		clamped->setValue(1.);
		clamped->stepBy(true, false);

		auto scrubbing = makeNumber();

		auto validation = makeRow();
		const auto samples = {
			std::pair { "invalid", invalid },
			std::pair { "warning (clamped)", clamped },
			std::pair { "scrub", scrubbing }
		};
		for (auto&& [title, field] : samples) {
			auto pair = makeGallerySection(title);
			pair->addChild(field);
			validation->addChild(::hg::move(pair));
		}

		section_.addChild(::hg::move(validation));

		/**/

		auto path = makeInputText(UikitComponentNames::fieldMonoText);
		path->setValue("assets/textures/3f2504e0-4f89-11d3-9a0c-0305e82c3301.ktx");

		auto sentence = makeInputText();
		sentence->setValue("A long sentence which does not fit into a narrow field and ends in an ellipsis.");

		auto texts = makeRow();
		for (auto&& field : { path, sentence }) {
			setFieldWidth(*field, galleryTextFieldWidth);
			texts->addChild(field);
		}

		section_.addChild(::hg::move(texts));
	}

	void applyRowState(auto& input_, const RowState state_) {
		switch (state_) {
			case RowState::eDefault: {
				break;
			}
			case RowState::eMixed: {
				input_.setMixed(true);
				break;
			}
			case RowState::eNoValue: {
				input_.onBindingMissing(attr::InputData::value, true);
				break;
			}
			case RowState::eDisabled: {
				input_.disable();
				break;
			}
			case RowState::eReadOnly: {
				input_.setReadOnly(true);
				break;
			}
		}
	}

	sptr<FieldRow> makeFormRow(const StringView label_, const sptr<InputBase>& input_, sptr<Widget> control_) {
		auto row = makeFieldRow(label_, input_, ::hg::move(control_));
		row->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, galleryFormWidth });
		row->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryFormWidth });

		return row;
	}

	Vector<sptr<FieldRow>> addInputRows(VerticalLayout& section_, const RowState state_) {

		auto rows = Vector<sptr<FieldRow>> {};
		const auto add = [&](const StringView label_, const auto& input_, sptr<Widget> control_ = nullptr) {
			applyRowState(*input_, state_);
			auto row = makeFormRow(label_, input_, ::hg::move(control_));
			section_.addChild(row);
			rows.push_back(::hg::move(row));
		};

		auto number = makeInputFloat("m");
		number->setDefaultValue(SomeVal<f64>(0.));
		number->setValue(0.45);
		add("Number", number);

		auto text = makeInputText();
		text->setDefaultValue(SomeVal<String>(String { "Lamp" }));
		text->setValue("Lamp");
		add("Text", text);

		auto segment = makeInputSegment(Vector<String> { "Off", "Low", "High" });
		segment->setDefaultValue(SomeVal<u32>(1u));
		segment->setValue(1u);
		add("Segment", segment);
		if (state_ == RowState::eMixed) {
			segment->setMixedValues(Vector<u32> { 0u, 2u });
		}

		auto checkbox = makeInputCheckbox(CheckboxStyle::eLamp, "Cast shadows");
		checkbox->setDefaultValue(SomeVal<bool>(true));
		checkbox->setValue(true);
		add("Checkbox", checkbox);

		auto toggle = makeInputSwitch();
		toggle->setDefaultValue(SomeVal<bool>(false));
		toggle->setValue(false);
		add("Switch", toggle);

		auto dropdown = makeInputDropdown(Vector<String> { "Point", "Spot", "Directional" });
		dropdown->setDefaultValue(SomeVal<u32>(0u));
		dropdown->setValue(0u);
		add("Dropdown", dropdown);

		auto intensity = makeInputFloat();
		intensity->setDefaultValue(SomeVal<f64>(800.));
		intensity->setValue(800.);

		auto unit = makeInputDropdown(Vector<String> { "lux", "lumen", "candela" });
		unit->setValue(1u);
		applyRowState(*unit, state_);
		add("Intensity", intensity, makeUnitField(intensity, unit));

		return rows;
	}

	void addCodeLink(VerticalLayout& section_) {

		auto caption = makeCaption("Opened 0 times");
		// The link runs a copy of the callback, so the count is shared
		auto opened = make_sptr<u32>(0u);
		const auto countOpen = [caption, opened] {
			const auto times = ++*opened;
			caption->setText(String { std::format("Opened {} time{}", times, times == 1u ? "" : "s") });
		};

		auto link = makeCodeLink(
			CodeLinkOptions {
				.file = "KitGalleryPanel.cpp",
				.line = 42u,
				.leading = makeIcon("kit.code", UikitComponentNames::codeLinkIcon, section_),
				.trailing = makeIcon("kit.external", UikitComponentNames::codeLinkIcon, section_),
				.onOpen = countOpen
			}
		);

		section_.addChild(makeFormRow("Source", nullptr, ::hg::move(link)));
		section_.addChild(::hg::move(caption));
	}

	void addLockedRows(VerticalLayout& section_, ref<TooltipService> tooltips_) {

		for (const auto& row : addInputRows(section_, RowState::eDisabled)) {
			tooltips_.attach(row, TooltipContent {
				.text = "The selected object does not support this setting.",
				.kbd = {}
			});
		}

		for (const auto& row : addInputRows(section_, RowState::eReadOnly)) {
			tooltips_.attach(row, TooltipContent {
				.text = "This value is computed from other settings.",
				.kbd = {}
			});
		}
	}

	void addRejected(VerticalLayout& section_) {

		auto number = makeInputFloat("m");
		number->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		number->setDefaultValue(SomeVal<f64>(2.));
		number->setValue(2.);
		// Typed and committed, as a user does it
		number->setEditText("9");
		number->updateValueAndValidity(true, true);

		section_.addChild(makeFormRow("Range 1 to 4", number, nullptr));
	}

	void addContextMenu(VerticalLayout& section_) {

		auto area = makeRow();
		area->set<attr::BoxLayout::padding>(galleryPadding);
		area->addChild(makeCaption("Right-click here"));

		auto provider = make_sptr<ContextMenuProvider>();
		provider->setContent(::hg::move(area));
		provider->onContextMenu(
			[](const auto& event_) {
				const auto close = [] { return true; };
				auto& builder = event_.builder;

				auto open = builder.addItem("open"sv);
				open.setTitle("Open"sv).setIcon("menu.open"sv).setShortcut("Enter"sv).setAction(close);
				auto openWindow = builder.addItem("open-window"sv);
				openWindow.setTitle("Open in new window"sv).setIcon("menu.open-window"sv).setAction(close);

				auto rename = builder.addItem("rename"sv);
				rename.setTitle("Rename"sv).setIcon("menu.rename"sv).setShortcut("F2"sv).setAction(close)
					.setSpacer(true, false);
				auto duplicate = builder.addItem("duplicate"sv);
				duplicate.setTitle("Duplicate"sv).setIcon("menu.duplicate"sv).setShortcut("Ctrl D"sv).setAction(close);
				auto references = builder.addItem("references"sv);
				references.setTitle("Find references"sv).setIcon("menu.references"sv).setAction(close);

				auto material = builder.addItem("material"sv);
				material.setTitle("Material"sv).setIcon("menu.material"sv).setSpacer(true, false).setHeading("Create"sv);
				auto newMaterial = material.addSubItem("material-new"sv);
				newMaterial.setTitle("New material"sv).setAction(close);

				auto remove = builder.addItem("delete"sv);
				remove.setTitle("Delete"sv).setIcon("menu.delete"sv).setShortcut("Del"sv).setAction(close)
					.setSpacer(true, false).setDestructive(true);

				return EventResponse::eHandled;
			}
		);

		section_.addChild(::hg::move(provider));
	}

	sptr<VerticalLayout> makeGallerySection(const StringView title_) {
		auto section = make_sptr<VerticalLayout>();
		section->set<attr::FlexLayout::rowGap>(galleryGap);
		section->addChild(makeCaption(title_));

		return section;
	}
}
