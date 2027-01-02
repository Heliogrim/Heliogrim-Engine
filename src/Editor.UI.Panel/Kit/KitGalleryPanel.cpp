#include "KitGalleryPanel.hpp"

#include <Editor.UI/Widget/ClickChip.hpp>
#include <Editor.UI/Widget/IconButton.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>

#include "../Properties/ComponentChips.hpp"
#include "../Properties/ComponentTree.hpp"
#include "../Properties/ComponentTreePopup.hpp"
#include "../Properties/LockBar.hpp"
#include "../Properties/PropertyHead.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Reflect;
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
	constexpr auto galleryWideRowWidth = 480.F;
	constexpr auto galleryNarrowRowWidth = 200.F;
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

	/* A chip row of made-up components; the one at shown_ is on, the actor without one. */
	[[nodiscard]] sptr<Widget> makeGalleryChips(
		const u32 count_,
		const Opt<u32> shown_,
		wptr<TooltipService> tooltips_
	);

	template <typename Widget_>
	void applyState(ref<Widget_> widget_, const GalleryState state_);

	template <typename Input_>
	void setFieldWidth(ref<Input_> input_, const f32 width_);

	void addButtons(ref<VerticalLayout> section_);

	void addIconButtons(ref<VerticalLayout> section_);

	void addSegments(ref<VerticalLayout> section_);

	void addCheckboxes(ref<VerticalLayout> section_);

	void addToggles(ref<VerticalLayout> section_);

	void addLabels(ref<VerticalLayout> section_);

	void addNotices(ref<VerticalLayout> section_);

	void addTooltips(ref<VerticalLayout> section_, ref<TooltipService> tooltips_);

	void applyRowState(auto& input_, const RowState state_);

	sptr<FieldRow> makeFormRow(const StringView label_, Vector<sptr<InputBase>> inputs_, sptr<Widget> control_);

	sptr<FieldRow> makeFluidRow(const StringView label_, const sptr<InputBase>& input_);

	Vector<sptr<FieldRow>> addInputRows(VerticalLayout& section_, const RowState state_);

	void addCodeLink(VerticalLayout& section_);

	void addLockedRows(VerticalLayout& section_, ref<TooltipService> tooltips_);

	void addRejected(VerticalLayout& section_);

	void addContextMenu(VerticalLayout& section_);

	void addFields(ref<VerticalLayout> section_);

	void addSearchFields(ref<VerticalLayout> section_);

	// The tree of the "+N" chip over sample names, a second click on the chip closes it
	void openSampleTree(
		ref<const sptr<ComponentTreePopup>> state_,
		ref<const sptr<Widget>> chip_,
		Vector<ComponentTreeItem> items_,
		ref<const engine::acs::ComponentKey> shown_,
		std::function<void(ref<const engine::acs::ComponentKey>)> onPick_
	);

	void addOverflowRows(ref<VerticalLayout> section_);

	[[nodiscard]] sptr<Text> makeHint(const StringView text_);

	void addSections(VerticalLayout& section_);

	[[nodiscard]] sptr<InputVec> makeVector(
		const u32 axes_,
		const StringView unit_,
		ref<const math::dvec3> default_,
		ref<const math::dvec3> value_,
		sptr<Widget> link_ = nullptr,
		const StringView letters_ = "XYZ"
	);

	void addVectorRows(VerticalLayout& section_);

	void addSliders(ref<VerticalLayout> section_, wptr<TooltipService> tooltips_);

	// Four cascades, with the tooltips of the two words
	[[nodiscard]] sptr<CascadeSplit> makeGallerySplit(
		const f32 near_,
		const f32 far_,
		wptr<TooltipService> tooltips_
	);

	void addDirections(ref<VerticalLayout> section_);

	void addGradientRows(ref<VerticalLayout> section_);

	void addSwatchRows(ref<VerticalLayout> section_);

	void addColorPickers(ref<VerticalLayout> section_, ref<const sptr<TooltipService>> tooltips_);

	[[nodiscard]] sptr<VerticalLayout> makeCascadeRows(wptr<TooltipService> tooltips_);

	[[nodiscard]] sptr<Collapse> makeShadowAdvanced();

	void addDependentRows(VerticalLayout& section_, wptr<TooltipService> tooltips_);

	void addComponentTree(ref<VerticalLayout> section_);

	void addPanelHead(ref<VerticalLayout> section_, wptr<TooltipService> tooltips_);

	[[nodiscard]] sptr<VerticalLayout> makeGallerySection(const StringView title_);
}

/**/

sptr<Widget> editor::ui::makeKitGalleryPanel(ref<const sptr<TooltipService>> tooltips_) {
	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	column->set<attr::BoxLayout::padding>(galleryPadding);
	column->set<attr::FlexLayout::rowGap>(galleryGap * 2.F);

	/**/

	auto buttons = makeGallerySection("Buttons");
	addButtons(*buttons);
	column->addChild(::hg::move(buttons));

	auto iconButtons = makeGallerySection("Icon buttons");
	addIconButtons(*iconButtons);
	column->addChild(::hg::move(iconButtons));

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

	auto overflow = makeGallerySection("Overflow row");
	addOverflowRows(*overflow);
	column->addChild(::hg::move(overflow));

	auto notices = makeGallerySection("Notice");
	addNotices(*notices);
	column->addChild(::hg::move(notices));

	auto tooltips = makeGallerySection("Tooltip");
	addTooltips(*tooltips, *tooltips_);
	column->addChild(::hg::move(tooltips));

	auto fields = makeGallerySection("Field states");
	addFields(*fields);
	column->addChild(::hg::move(fields));

	auto search = makeGallerySection("Search");
	addSearchFields(*search);
	column->addChild(::hg::move(search));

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
	addLockedRows(*locked, *tooltips_);
	column->addChild(::hg::move(locked));

	auto rejected = makeGallerySection("Rejected entry");
	addRejected(*rejected);
	column->addChild(::hg::move(rejected));

	auto contextMenu = makeGallerySection("Context menu");
	addContextMenu(*contextMenu);
	column->addChild(::hg::move(contextMenu));

	auto sections = makeGallerySection("Sections");
	addSections(*sections);
	column->addChild(::hg::move(sections));

	auto vectorRows = makeGallerySection("Vector rows");
	addVectorRows(*vectorRows);
	column->addChild(::hg::move(vectorRows));

	auto sliders = makeGallerySection("Sliders");
	addSliders(*sliders, tooltips_);
	column->addChild(::hg::move(sliders));

	auto directions = makeGallerySection("Direction");
	addDirections(*directions);
	column->addChild(::hg::move(directions));

	auto gradients = makeGallerySection("Gradients");
	addGradientRows(*gradients);
	column->addChild(::hg::move(gradients));

	auto swatches = makeGallerySection("Swatches");
	addSwatchRows(*swatches);
	column->addChild(::hg::move(swatches));

	auto colorPickers = makeGallerySection("Color picker");
	addColorPickers(*colorPickers, tooltips_);
	column->addChild(::hg::move(colorPickers));

	auto componentTree = makeGallerySection("Component tree");
	addComponentTree(*componentTree);
	column->addChild(::hg::move(componentTree));

	auto dependentRows = makeGallerySection("Dependent rows");
	addDependentRows(*dependentRows, tooltips_);
	column->addChild(::hg::move(dependentRows));

	auto panelHead = makeGallerySection("Panel head");
	addPanelHead(*panelHead, tooltips_);
	column->addChild(::hg::move(panelHead));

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

			} else if constexpr (requires { widget_.setEnabled(false); }) {
				widget_.setEnabled(false);

			} else {
				widget_.setStyleState(InteractiveStateFlagBits::eDisable, true);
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

	void addIconButtons(ref<VerticalLayout> section_) {
		auto row = makeRow();
		auto idle = makeIconButton("panel.lock", {});
		auto on = makeIconButton("panel.lock", {});
		on->setStyleState(InteractiveStateFlagBits::eSelected, true);
		auto disabled = makeIconButton("panel.more", {});
		disabled->setEnabled(false);
		row->addChild(::hg::move(idle));
		row->addChild(::hg::move(on));
		row->addChild(::hg::move(disabled));
		section_.addChild(::hg::move(row));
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
						GalleryState::eIdle,
						GalleryState::eHover,
						GalleryState::ePress,
						GalleryState::eFocus,
						GalleryState::eDisabled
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

		auto clickChips = makeRow();
		auto idle = makeClickChip("Idle", {}, "panel.actor");
		auto on = makeClickChip("On", {});
		on->setOn(true);
		auto disabled = makeClickChip("Disabled", {});
		disabled->setEnabled(false);
		clickChips->addChild(::hg::move(idle));
		clickChips->addChild(::hg::move(on));
		clickChips->addChild(::hg::move(disabled));
		section_.addChild(::hg::move(clickChips));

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

	void addSearchFields(ref<VerticalLayout> section_) {
		auto row = makeRow();

		// The second one shows typed text and a total
		for (const auto text : { ""sv, "scale"sv }) {
			auto field = makeSearchField(
				"Search",
				makeIcon("header.search"sv, UikitComponentNames::searchIcon, section_)
			);
			field->setValue(text);
			if (not text.empty()) {
				field->setTrailing("4 hits");
			}
			setFieldWidth(*field, galleryTextFieldWidth);
			row->addChild(::hg::move(field));
		}

		section_.addChild(::hg::move(row));

		// The middle row is left out
		auto column = make_sptr<FilterColumn>();
		column->set<attr::FlexLayout::rowGap>(galleryGap);
		for (const auto* const name : { "Location", "Rotation", "Scale" }) {
			auto line = make_sptr<VerticalLayout>();
			// A hidden child must not grow
			line->set<attr::BoxLayout::heightGrow>(0.F);
			line->addChild(makeIcon("header.search"sv, UikitComponentNames::searchIcon, section_));
			line->addChild(makeCaption(name));
			column->addChild(::hg::move(line));
		}
		column->setShown(column->children()->at(1uz), false);
		section_.addChild(::hg::move(column));

		// What a search marks: a label, a value and a match that was cut away
		const auto add = [&section_](const StringView component_, const StringView text_, const StringView part_) {
			auto text = make_sptr<Text>(ReflowClassList { component_ }, nullptr);
			text->setText(String { text_ });
			text->highlight(part_);
			text->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryTextFieldWidth });
			section_.addChild(::hg::move(text));
		};

		add(UikitComponentNames::fieldLabelText, "Scale"sv, "sca"sv);
		add(UikitComponentNames::fieldText, "Static Mesh"sv, "mesh"sv);
		add(
			UikitComponentNames::fieldText,
			"A long value that is cut before its last word, Material"sv,
			"material"sv
		);

		// Rows a search for "a" found: in the name, the selected item and a value that is cut
		auto number = makeInputFloat("m");
		number->setValue(0.45);

		auto scale = makeVector(3u, "m", math::dvec3 { 1. }, math::dvec3 { 1. });

		auto segment = makeInputSegment(Vector<String> { "Static", "Dynamic" });
		segment->setValue(0u);

		// A text field shows a set value from its first tick on, a reset at once, and only a shown value is marked
		auto text = makeInputText();
		text->setDefaultValue(SomeVal<String>(String { "A long value that is cut before its last word, Material" }));
		text->reset();

		for (const auto& [name, input] : std::initializer_list<std::pair<StringView, sptr<InputBase>>> {
			{ "Mass", number },
			{ "Scale", scale },
			{ "Mobility", segment },
			{ "Material", text }
		}) {
			auto found = makeFormRow(name, Vector<sptr<InputBase>> { input }, nullptr);
			found->highlight("a");
			section_.addChild(::hg::move(found));
		}
	}

	void openSampleTree(
		ref<const sptr<ComponentTreePopup>> state_,
		ref<const sptr<Widget>> chip_,
		Vector<ComponentTreeItem> items_,
		ref<const engine::acs::ComponentKey> shown_,
		std::function<void(ref<const engine::acs::ComponentKey>)> onPick_
	) {
		if (closeComponentTree(state_)) {
			return;
		}

		auto tree = makeComponentTree();
		tree->setItems(::hg::move(items_), shown_);

		const auto state = std::weak_ptr { state_ };
		tree->onPick = [state, onPick = ::hg::move(onPick_)](ref<const engine::acs::ComponentKey> key_) {
			// Before closing, which drops the tree and with it this handler
			onPick(key_);
			::hg::discard = closeComponentTree(state);
		};
		tree->onClose = [state]() { ::hg::discard = closeComponentTree(state); };

		showComponentTree(state, ::hg::move(tree), chip_);
	}

	void addOverflowRows(ref<VerticalLayout> section_) {
		constexpr auto names = std::array { "Transform", "Mesh", "Material", "Light", "Camera", "Audio" };

		for (const auto width : { galleryWideRowWidth, galleryNarrowRowWidth }) {
			auto items = Vector<sptr<Widget>> {};
			auto samples = Vector<ComponentTreeItem> {};
			auto chips = Vector<wptr<ClickChip>> {};
			for (const auto* const name : names) {
				const auto chip = makeClickChip(name, {});
				// The last one is current, so the narrow row marks its "+N" chip
				chip->setOn(items.size() + 1uz == names.size());
				items.emplace_back(chip);

				auto key = engine::acs::ComponentKey {};
				key.serial = static_cast<engine::acs::ComponentSerial>(items.size());
				samples.emplace_back(ComponentTreeItem { .key = key, .label = chip->label() });
				chips.emplace_back(chip);
			}

			auto more = makeMoreChip({});
			auto row = makeOverflowRow(more);
			row->onOverflow = [more](const u32 hidden_, const bool currentHidden_) {
				more->setLabel(String { std::format("+{} \u25BE", hidden_) });
				more->setOn(currentHidden_);
			};
			row->setItems(items);
			row->setCurrent(Some(static_cast<u32>(items.size() - 1uz)));

			// Weak, the row holds the chip which holds this handler
			more->onClick = [
					state = make_sptr<ComponentTreePopup>(),
					anchor = wptr<Widget> { more },
					weakRow = std::weak_ptr { row },
					samples = ::hg::move(samples),
					chips = ::hg::move(chips),
					// Shared, ActionButton runs a copy of this handler
					current = make_sptr<u32>(static_cast<u32>(items.size() - 1uz))
				]() {
					const auto chip = anchor.lock();
					if (chip == nullptr) {
						return;
					}

					openSampleTree(
						state,
						chip,
						samples,
						samples[*current].key,
						[current, weakRow, chips](ref<const engine::acs::ComponentKey> key_) {
							const auto row = weakRow.lock();
							if (row == nullptr) {
								return;
							}

							*current = static_cast<u32>(key_.serial) - 1u;
							for (auto i = 0u; i < chips.size(); ++i) {
								if (const auto item = chips[i].lock(); item != nullptr) {
									item->setOn(i == *current);
								}
							}
							row->setCurrent(Some(*current));
						}
					);
				};

			row->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width });
			row->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, width });
			section_.addChild(::hg::move(row));
		}
	}

	void applyRowState(auto& input_, const RowState state_) {
		switch (state_) {
			case RowState::eDefault: {
				break;
			}
			case RowState::eMixed: {
				// A range is mixed per end, its rows set that themselves
				if constexpr (requires { input_.setMixed(true); }) {
					input_.setMixed(true);

				} else {
					assertd(false);
				}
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

	sptr<FieldRow> makeFormRow(const StringView label_, Vector<sptr<InputBase>> inputs_, sptr<Widget> control_) {
		auto row = makeFieldRow(label_, ::hg::move(inputs_), ::hg::move(control_));
		row->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, galleryFormWidth });
		row->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryFormWidth });

		return row;
	}

	sptr<FieldRow> makeFluidRow(const StringView label_, const sptr<InputBase>& input_) {
		// Unlike a form row it shrinks with a narrow panel
		auto row = makeFieldRow(label_, input_);
		row->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryFormWidth });

		return row;
	}

	Vector<sptr<FieldRow>> addInputRows(VerticalLayout& section_, const RowState state_) {

		auto rows = Vector<sptr<FieldRow>> {};
		const auto add = [&](
			const StringView label_,
			const auto& input_,
			sptr<Widget> control_ = nullptr,
			sptr<InputBase> unit_ = nullptr
		) {
			applyRowState(*input_, state_);
			auto inputs = Vector<sptr<InputBase>> { input_ };
			if (unit_ != nullptr) {
				inputs.push_back(::hg::move(unit_));
			}

			auto row = makeFormRow(label_, ::hg::move(inputs), ::hg::move(control_));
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
		unit->setDefaultValue(SomeVal<u32>(1u));
		unit->setValue(1u);
		applyRowState(*unit, state_);
		add("Intensity", intensity, makeUnitField(intensity, unit), unit);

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

		section_.addChild(makeFormRow("Source", {}, ::hg::move(link)));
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

		section_.addChild(makeFormRow("Range 1 to 4", { number }, nullptr));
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

	sptr<Text> makeHint(const StringView text_) {
		auto hint = makeCaption(text_);
		hint->getStyleAttributes().update<attr::TextStyle::textWrap>(ReflowWrap::eWrap);

		return hint;
	}

	void addSections(VerticalLayout& section_) {

		// A section hugs its content, so its rows had no room to grow into
		section_.set<attr::BoxLayout::widthGrow>(1.F);

		const auto makeBody = [](ref<const sptr<FieldRow>> row_) {
			auto body = make_sptr<VerticalLayout>();
			body->set<attr::BoxLayout::widthGrow>(1.F);
			body->addChild(row_);

			return body;
		};

		section_.addChild(makeHint("Click a header to open or close its section."));
		section_.addChild(makeHint("Open at the start, with an icon and a trailing text in its header."));

		auto open = makeSection("Transform", makeIcon("kit.info", UikitComponentNames::codeLinkIcon, section_));
		Cast<FoldHeader>((*open->children())[0])->setTrailing("3 components");
		const auto location = makeVector(3u, "m", math::dvec3 { 0., 0., 0. }, { 4., 2., -1. });
		open->setContent(makeBody(makeFluidRow("Location", location)));
		section_.addChild(::hg::move(open));

		section_.addChild(makeHint("Closed at the start."));

		auto mass = makeInputFloat("kg");
		mass->setDefaultValue(SomeVal<f64>(1.));
		mass->setValue(12.);

		auto closed = makeSection("Physics");
		closed->collapse();
		closed->setContent(makeBody(makeFluidRow("Mass", mass)));
		section_.addChild(::hg::move(closed));

		section_.addChild(makeHint("The fold at the end names how many rows it hides and which."));

		auto mobility = makeInputSegment(Vector<String> { "Static", "Movable" });
		mobility->setDefaultValue(SomeVal<u32>(0u));
		mobility->setValue(0u);

		auto tags = makeInputText();
		tags->setDefaultValue(SomeVal<String>(String {}));
		tags->setValue("Lamp");

		auto hidden = makeBody(makeFluidRow("Mobility", mobility));
		hidden->addChild(makeFluidRow("Tags", tags));

		auto advanced = makeAdvancedFold(2u, "Mobility, tags");
		advanced->setContent(::hg::move(hidden));

		auto shadows = makeInputSwitch();
		shadows->setDefaultValue(SomeVal<bool>(true));
		shadows->setValue(true);

		auto body = makeBody(makeFluidRow("Cast shadows", shadows));
		body->addChild(::hg::move(advanced));

		auto withFold = makeSection("Rendering");
		withFold->setContent(::hg::move(body));
		section_.addChild(::hg::move(withFold));
	}

	sptr<InputVec> makeVector(
		const u32 axes_,
		const StringView unit_,
		ref<const math::dvec3> default_,
		ref<const math::dvec3> value_,
		sptr<Widget> link_,
		const StringView letters_
	) {
		auto vec = makeInputVec(axes_, unit_, ::hg::move(link_), letters_);
		vec->setDefaultValue(SomeVal<math::dvec3>(default_));
		vec->setValue(value_);

		return vec;
	}

	void addVectorRows(VerticalLayout& section_) {

		// A section hugs its content, so its rows had no room to grow into
		section_.set<attr::BoxLayout::widthGrow>(1.F);

		constexpr auto zero = math::dvec3 { 0., 0., 0. };
		constexpr auto one = math::dvec3 { 1., 1., 1. };
		const auto add = [&](const StringView hint_, const StringView label_, const sptr<InputVec>& vec_) {
			section_.addChild(makeHint(hint_));
			section_.addChild(makeFluidRow(label_, vec_));
		};

		const auto location = makeVector(3u, "m", zero, { 4., 2., -1. });
		auto provider = make_sptr<ContextMenuProvider>();
		provider->setContent(makeFluidRow("Location", location));
		provider->onContextMenu(
			[location](const auto& event_) {
				constexpr auto entries = std::array {
					std::pair { "reset-x"sv, "Reset X"sv },
					std::pair { "reset-y"sv, "Reset Y"sv },
					std::pair { "reset-z"sv, "Reset Z"sv }
				};

				for (auto idx = 0u; idx < entries.size(); ++idx) {
					auto item = event_.builder.addItem(entries[idx].first);
					item.setTitle(entries[idx].second).setAction(
						[location, idx] {
							location->resetAxis(idx);
							return true;
						}
					);
				}

				return EventResponse::eHandled;
			}
		);
		section_.addChild(makeHint("Right-click the row to reset one axis, or use the label's button to reset all."));
		section_.addChild(::hg::move(provider));

		add("Drag a field to scrub its angle.", "Rotation", makeVector(3u, "°", zero, { 0., 90., 0. }));

		const auto scale = makeVector(
			3u,
			{},
			one,
			{ 1., 2., 3. },
			makeIcon("kit.link", UikitComponentNames::vectorLinkIcon, section_)
		);
		scale->setLinked(true);
		add("Linked: change one axis and the others keep their ratio. The link button unlinks.", "Scale", scale);

		add("Two axes: drag either field or type a value into it.", "Tiling", makeVector(2u, {}, one, { 4., 4., 0. }));

		const auto mixed = makeVector(3u, "m", zero, { 1., 2., 3. });
		mixed->setMixed(0u, true);
		mixed->setMixed(2u, true);
		add("Mixed: the selected objects differ in X and Z. Each axis is set on its own, for all of them.", "Mixed", mixed);

		const auto missing = makeVector(3u, "m", zero, zero);
		missing->onBindingMissing(attr::InputData::value, true);
		add("No value: the fields cannot be edited until the object supplies a value.", "No value", missing);

		const auto locked = makeVector(3u, "m", zero, { 1., 2., 3. });
		locked->setReadOnly(true);
		add("Read-only: select and copy, but no edit.", "Read-only", locked);

		const auto rejected = makeVector(3u, "m", { 2., 2., 2. }, { 2., 2., 2. });
		rejected->setLimits(1., 4.);
		add("Y refused a 9, the range is 1 to 4. Type a value in range to clear it.", "Rejected", rejected);
		// Typed and committed, as a user does it
		rejected->axis(1u)->setEditText("9");
		rejected->axis(1u)->updateValueAndValidity(true, true);

		const auto colour = makeVector(3u, {}, one, { 1., 0.5, 0.25 }, nullptr, "RGB");
		add("Letters: the tabs of a color read R, G and B.", "Color", colour);
	}

	void addGradientRows(ref<VerticalLayout> section_) {
		struct Variant {
			StringView label;
			GalleryState state;
		};

		const auto variants = [](const StringView part_) {
			return std::array {
				Variant { part_, GalleryState::eIdle },
				Variant { "Hover", GalleryState::eHover },
				Variant { "Focus", GalleryState::eFocus },
				Variant { "Disabled", GalleryState::eDisabled }
			};
		};

		const auto fixWidth = [](auto& widget_) {
			widget_.template set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, galleryFieldWidth });
			widget_.template set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryFieldWidth });
		};

		const auto addBars = [&](const StringView part_, const auto make_) {
			for (const auto& variant : variants(part_)) {
				auto bar = make_();
				fixWidth(*bar);
				// Hover and focus show on the handle, disabled comes down from the track
				if (variant.state == GalleryState::eDisabled) {
					applyState(*bar, variant.state);

				} else {
					applyState(*bar->handle(0u), variant.state);
				}
				section_.addChild(makeFormRow(variant.label, {}, ::hg::move(bar)));
			}
		};
		addBars("Hue bar", makeHueBar);
		addBars("Kelvin bar", makeKelvinBar);

		// The handle hangs over the edges of an area, and its ring further
		const auto room = editorTokens.size.colorAreaHandle * 0.5F + editorTokens.size.sliderHandleRing;
		for (const auto& variant : variants("Area")) {
			auto area = makeColorArea();
			fixWidth(*area);
			area->setAreaPosition({ 0.62, 0.86 });
			applyState(*area, variant.state);

			auto row = makeRow();
			row->set<attr::BoxLayout::padding>(Padding { room });
			row->addChild(::hg::move(area));
			section_.addChild(makeFormRow(variant.label, {}, ::hg::move(row)));
		}
	}

	void addSwatchRows(ref<VerticalLayout> section_) {
		const auto addRow = [&](
			const StringView label_,
			const StringView component_,
			ref<const Opt<math::dvec3>> color_,
			std::initializer_list<GalleryState> states_
		) {
			auto row = makeRow();
			// The row cuts at its own box, the focus ring needs the room
			row->set<attr::BoxLayout::padding>(Padding { editorTokens.size.sliderHandleRing });
			for (const auto state : states_) {
				auto swatch = makeColorSwatch(component_);
				// Only a swatch which picks takes hover and focus
				swatch->onPick = [](math::dvec3) {};
				swatch->setColor(color_);
				applyState(*swatch, state);
				row->addChild(::hg::move(swatch));
			}
			section_.addChild(makeFormRow(label_, {}, ::hg::move(row)));
		};

		const auto sample = math::dvec3 { 1., 0.5, 0.25 };
		const auto states = { GalleryState::eIdle, GalleryState::eHover, GalleryState::eFocus };
		addRow("Color", UikitComponentNames::colorSwatch, sample, states);
		addRow("Empty", UikitComponentNames::colorSwatch, None, { GalleryState::eIdle });
		addRow("Recent", UikitComponentNames::colorSwatchRecent, sample, states);
	}

	void addColorPickers(ref<VerticalLayout> section_, ref<const sptr<TooltipService>> tooltips_) {
		const auto recents = make_sptr<RecentColors>();
		for (const auto& color : {
			math::dvec3 { 0.8, 0.05, 0.05 },
			math::dvec3 { 0.05, 0.5, 0.1 },
			math::dvec3 { 0.9, 0.7, 0.1 },
			math::dvec3 { 0.2, 0.2, 0.2 }
		}) {
			recents->add(color);
		}

		const auto width = ReflowUnit { ReflowUnitType::eAbsolute, editorTokens.size.colorPickerWidth };
		auto grid = make_sptr<UniformGridLayout>();
		grid->set<attr::BoxLayout::widthGrow>(1.F);
		grid->set<attr::GridCell::cellMinWidth>(width);
		grid->set<attr::GridCell::cellMaxWidth>(width);
		grid->set<attr::FlexLayout::colGap>(editorTokens.size.colorPickerGap);
		grid->set<attr::FlexLayout::rowGap>(editorTokens.size.colorPickerGap);

		auto event = makeCaption("Last event: none");

		const auto options = ColorPickerOptions {
			.recent = recents,
			.eyedropperIcon = [](ref<const Widget> button_) {
				return makeIcon("picker.eyedropper", EditorUiComponentNames::iconButtonGlyph, button_);
			},
			.tooltips = tooltips_
		};
		const auto addPicker = [&](const ColorPickerTab tab_, ref<const math::dvec3> color_) {
			auto picker = makeColorPicker(options);
			picker->setTab(tab_);
			picker->open(color_);
			::hg::discard = picker->onInputChange(
				[weak = wptr<ColorPicker> { picker }, line = wptr<Text> { event }, recents, start = color_](
				ref<const InputChangeEvent> event_
			) mutable {
					const auto source = weak.lock();
					const auto text = line.lock();
					if (source == nullptr || text == nullptr) {
						return EventResponse::eUnhandled;
					}

					auto phase = "change"sv;
					if (event_.phase == InputChangePhase::eCommit) {
						phase = "commit"sv;
						start = source->value();
						recents->add(start);

					} else if (event_.phase == InputChangePhase::eCancel) {
						phase = "cancel"sv;
						// The picker leaves the restore to its owner; ahead of the line, which shows that color
						source->open(start);
					}
					const auto hex = math::formatHexColor(math::linearToSrgb(source->value()));
					text->setText(String { std::format("Last event: {} {}", phase, std::string_view { hex }) });
					return EventResponse::eConsumed;
				}
			);
			grid->addChild(picker);
			picker->setParent(grid);
		};
		addPicker(ColorPickerTab::eTemperature, math::kelvinToLinear(3200.));
		addPicker(ColorPickerTab::eRgb, math::dvec3 { 0.05, 0.3, 1. });
		addPicker(ColorPickerTab::eHsv, math::dvec3 { 1., 0.2, 0.02 });

		section_.addChild(
			makeCaption("Enter confirms a color and adds it to the recent ones, Esc takes the change back")
		);
		section_.addChild(::hg::move(grid));
		section_.addChild(::hg::move(event));
	}

	void addSliders(ref<VerticalLayout> section_, wptr<TooltipService> tooltips_) {
		constexpr auto endless = static_cast<f64>(std::numeric_limits<f32>::max());

		struct Scale {
			SliderScale scale;
			math::dvec2 limits;
			Opt<math::dvec2> span;
			f64 value;
		};

		const auto scales = std::array {
			Scale { SliderScale::eLinear, { 1., 179. }, None, 60. },
			Scale { SliderScale::eLog, { 0.1, 320. }, None, 10. },
			Scale { SliderScale::eLog, { 0., endless }, Some(math::dvec2 { 0.1, 320. }), 500. }
		};

		const auto make = [](ref<const Scale> scale_) {
			auto slider = makeSlider(scale_.scale);
			// Ahead of the limits, an endless limit needs the span
			if (scale_.span.has_value()) {
				slider->setSpan(*scale_.span);
			}
			slider->getDataAttributes().update<attr::InputData::limits>(scale_.limits);
			slider->setValue(scale_.value);
			slider->track()->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, galleryFieldWidth });
			slider->track()->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryFieldWidth });
			return slider;
		};

		// Two rows per scale, six of them are wider than the gallery
		for (const auto& scale : scales) {
			auto row = makeRow();

			constexpr auto states = std::array {
				GalleryState::eIdle, GalleryState::eHover, GalleryState::eFocus, GalleryState::eDisabled
			};
			for (const auto state : states) {
				auto slider = make(scale);
				// Hover and focus show on the handle, disabled comes down from the slider
				if (state == GalleryState::eHover) {
					slider->track()->handle(0u)->setStyleState(InteractiveStateFlagBits::eHover, true);

				} else if (state == GalleryState::eFocus) {
					slider->track()->handle(0u)->setStyleState(InteractiveStateFlagBits::eFocus, true);

				} else {
					applyState(*slider, state);
				}
				row->addChild(::hg::move(slider));
			}
			section_.addChild(::hg::move(row));

			auto lockedRow = makeRow();

			auto mixed = make(scale);
			mixed->setMixed(true);
			lockedRow->addChild(::hg::move(mixed));

			auto readOnly = make(scale);
			readOnly->setReadOnly(true);
			lockedRow->addChild(::hg::move(readOnly));

			section_.addChild(::hg::move(lockedRow));
		}

		// Sliders with a number beside them, on the default limits of 0 to 1
		const auto makeField = [] {
			auto field = makeSliderField();
			field->setValue(0.5);
			return field;
		};

		section_.addChild(makeFluidRow("Default", makeField()));

		// Without makeField, a log scale has no position for a value before it has its span
		auto endlessField = makeSliderField({}, SliderScale::eLog);
		// Ahead of the value, an endless limit needs the span
		endlessField->setSpan({ 0.1, 320. });
		endlessField->setLimits(0., endless);
		endlessField->setValue(500.);
		section_.addChild(makeFluidRow("Endless at 500", endlessField));

		// A range is mixed per end, so each kind of field adds its mixed row itself
		const auto addLocked = [&section_](const auto& make_) {
			auto disabled = make_();
			applyRowState(*disabled, RowState::eDisabled);
			section_.addChild(makeFluidRow("Disabled", disabled));

			auto readOnly = make_();
			applyRowState(*readOnly, RowState::eReadOnly);
			section_.addChild(makeFluidRow("Read-only", readOnly));
		};
		// Typed and committed, as a user does it
		const auto addRefused = [&section_](
			const StringView label_,
			const sptr<InputBase>& field_,
			InputFloat& number_,
			const StringView text_
		) {
			number_.setEditText(text_);
			number_.updateValueAndValidity(true, true);
			section_.addChild(makeFluidRow(label_, field_));
		};

		auto mixed = makeField();
		mixed->setMixed(true);
		section_.addChild(makeFluidRow("Mixed", mixed));
		addLocked(makeField);

		auto rejected = makeField();
		rejected->setLimits(1., 4.);
		rejected->setDefaultValue(SomeVal<f64>(2.));
		rejected->setValue(2.);
		addRefused("Range 1 to 4", rejected, *rejected->number(), "9");

		auto sourceAngle = makeSliderField("\u00B0");
		sourceAngle->setLimits(0., 90.);
		sourceAngle->setSpan({ 0., 2.4 });
		sourceAngle->setDefaultValue(SomeVal<f64>(0.53));
		sourceAngle->setValue(0.53);
		section_.addChild(makeFluidRow("Source angle", sourceAngle));

		// Ranges with a number for each end, on the default limits too
		const auto makeRange = [] {
			auto field = makeRangeField();
			field->setValue({ 0.25, 0.75 });
			return field;
		};

		section_.addChild(makeFluidRow("Default", makeRange()));

		auto touching = makeRangeField();
		touching->setValue({ 0.5, 0.5 });
		section_.addChild(makeFluidRow("Touching", touching));

		auto mixedRange = makeRange();
		mixedRange->setMixed(1u, true);
		section_.addChild(makeFluidRow("Mixed", mixedRange));
		addLocked(makeRange);

		auto reversed = makeRange();
		addRefused("Low above high", reversed, *reversed->number(0u), "0.9");

		auto focusedRange = makeRange();
		focusedRange->slider()->track()->handle(0u)->setStyleState(InteractiveStateFlagBits::eFocus, true);
		section_.addChild(makeFluidRow("Focus", focusedRange));

		auto distanceRange = makeRangeField("m", SliderScale::eLog);
		// Ahead of the value, a log scale has no position on the default limits from 0
		distanceRange->setLimits(0.1, 320.);
		distanceRange->setValue({ 1., 5.66 });
		section_.addChild(makeFluidRow("0.1 to 320 m", distanceRange));

		const auto makeSplit = [&tooltips_] { return makeGallerySplit(0.5F, 320.F, tooltips_); };

		auto focusedSplit = makeSplit();
		focusedSplit->track()->handle(0u)->setStyleState(InteractiveStateFlagBits::eFocus, true);
		section_.addChild(makeFluidRow("Focus", focusedSplit));

		auto mixedSplit = makeSplit();
		mixedSplit->setMixed(true);
		section_.addChild(makeFluidRow("Mixed", mixedSplit));

		addLocked(makeSplit);
	}

	sptr<CascadeSplit> makeGallerySplit(const f32 near_, const f32 far_, wptr<TooltipService> tooltips_) {

		auto split = makeCascadeSplit(near_, far_, 4u);
		if (const auto tooltips = tooltips_.lock(); tooltips != nullptr) {
			tooltips->attach(split->word(false), TooltipContent { .text = "Cascades of equal length" });
			tooltips->attach(
				split->word(true),
				TooltipContent { .text = "Short cascades near the camera, long ones far away" }
			);
		}

		return split;
	}

	void addDirections(ref<VerticalLayout> section_) {
		const auto make = [](const f64 azimuth_, const f64 elevation_) {
			auto field = makeDirectionField();
			field->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { 0., 90. }));
			field->setValue({ azimuth_, elevation_ });
			return field;
		};
		const auto add = [&section_](const StringView label_, const sptr<DirectionField>& field_) {
			section_.addChild(makeFormRow(label_, { field_ }, field_));
		};

		add("Idle", make(142., 38.));

		// Hover and focus show on the globe
		auto hover = make(142., 38.);
		hover->globe()->setStyleState(InteractiveStateFlagBits::eHover, true);
		add("Hover", hover);

		auto focus = make(142., 38.);
		focus->globe()->setStyleState(InteractiveStateFlagBits::eFocus, true);
		add("Focus", focus);

		add("Back side", make(0., 75.1));
		add("Straight above", make(0., 90.));

		// For the gallery only so far, the panel shows one actor at a time
		auto mixed = make(142., 38.);
		mixed->setMixed(0u, true);
		add("Mixed", mixed);

		// Typed and committed, as a user does it
		auto rejected = make(142., 38.);
		rejected->number(1u)->setEditText("120");
		rejected->number(1u)->updateValueAndValidity(true, true);
		add("Invalid", rejected);

		auto disabled = make(142., 38.);
		applyRowState(*disabled, RowState::eDisabled);
		add("Disabled", disabled);

		auto readOnly = make(142., 38.);
		applyRowState(*readOnly, RowState::eReadOnly);
		add("Read-only", readOnly);
	}

	sptr<VerticalLayout> makeCascadeRows(wptr<TooltipService> tooltips_) {

		constexpr auto nearPlane = 0.1F;
		constexpr auto farPlane = 320.F;

		auto split = makeGallerySplit(nearPlane, farPlane, tooltips_);
		split->setDefaultValue(SomeVal<CascadeSplitValue>(split->value()));

		auto distance = makeRangeField("m", SliderScale::eLog);
		distance->setSpan({ nearPlane, farPlane });
		distance->setLimits(0.1, 1000.);
		distance->setDefaultValue(SomeVal<math::dvec2>(math::dvec2 { nearPlane, farPlane }));
		distance->setValue({ nearPlane, farPlane });
		distance->onInputChange(
			[weak = wptr<CascadeSplit> { split }, self = distance.get()](const auto& event_) {
				const auto target = weak.lock();
				if (target && event_.phase == InputChangePhase::eCommit) {
					const auto low = static_cast<f32>(self->value().x);
					const auto high = static_cast<f32>(self->value().y);
					// The split panics on an empty range, and two distances may be one f32
					if (low < high) {
						target->setRange(low, high);
					}
				}
				return EventResponse::eHandled;
			}
		);

		// One cascade has no border, the split takes 2 to 4
		const auto shownCount = make_sptr<Signal<u32>>(4u);
		auto cascades = makeInputFloat();
		cascades->getDataAttributes().update<attr::InputData::limits>(math::dvec2 { 1., 4. });
		cascades->getDataAttributes().update<attr::InputData::step>(1.);
		cascades->setDefaultValue(SomeVal<f64>(4.));
		cascades->setValue(4.);
		cascades->onInputChange(
			[shownCount, weak = wptr<CascadeSplit> { split }, self = cascades.get()](const auto& event_) {
				if (const auto target = weak.lock(); target && event_.phase == InputChangePhase::eCommit) {
					const auto count = std::round(self->value());
					self->setValue(count);
					if (count > 1.) {
						target->setCount(static_cast<u32>(count));
					}
					shownCount->set(static_cast<u32>(count));
				}
				return EventResponse::eHandled;
			}
		);

		auto splitRow = makeShow(
			shownCount->source() | map([](ref<const u32> count_) { return count_ > 1u; }),
			[split] { return makeFluidRow("Cascade split", split); }
		);
		splitRow->set<attr::BoxLayout::widthGrow>(1.F);

		auto rows = make_sptr<VerticalLayout>();
		rows->set<attr::BoxLayout::widthGrow>(1.F);
		rows->set<attr::FlexLayout::rowGap>(galleryGap);
		rows->addChild(makeFluidRow("Distance", distance));
		rows->addChild(makeFluidRow("Cascades", cascades));
		rows->addChild(::hg::move(splitRow));
		rows->addChild(makeShadowAdvanced());
		return rows;
	}

	sptr<Collapse> makeShadowAdvanced() {
		auto bias = makeInputFloat();
		bias->setDefaultValue(SomeVal<f64>(0.5));
		bias->setValue(0.5);

		auto filter = makeInputSegment(Vector<String> { "Hard", "Soft" });
		filter->setDefaultValue(SomeVal<u32>(1u));
		filter->setValue(1u);

		auto contact = makeInputSwitch();
		contact->setDefaultValue(SomeVal<bool>(false));
		contact->setValue(false);

		auto body = make_sptr<VerticalLayout>();
		body->set<attr::BoxLayout::widthGrow>(1.F);
		body->set<attr::FlexLayout::rowGap>(galleryGap);
		body->addChild(makeFluidRow("Bias", bias));
		body->addChild(makeFluidRow("Filter", filter));
		body->addChild(makeFluidRow("Contact shadows", contact));

		auto advanced = makeAdvancedFold(3u, "bias, filter, contact shadows");
		advanced->setContent(::hg::move(body));
		return advanced;
	}

	void addDependentRows(VerticalLayout& section_, wptr<TooltipService> tooltips_) {

		// A section hugs its content, so its rows had no room to grow into
		section_.set<attr::BoxLayout::widthGrow>(1.F);

		const auto method = make_sptr<Signal<u32>>(0u);
		auto segment = makeInputSegment(Vector<String> { "Cascaded", "Virtual (VSM)" });
		segment->setDefaultValue(SomeVal<u32>(0u));
		segment->setValue(0u);
		// The segment owns the callback, a shared pointer to it would keep it alive forever
		segment->onInputChange(
			[method, self = segment.get()](const auto&) {
				method->set(self->value());
				return EventResponse::eHandled;
			}
		);
		section_.addChild(makeFluidRow("Method", segment));
		section_.addChild(makeHint("Rows below depend on the method; Virtual (VSM) shows its own set."));

		const auto addShown = [&](sptr<VerticalLayout> host_) {
			host_->set<attr::BoxLayout::widthGrow>(1.F);
			section_.addChild(::hg::move(host_));
		};
		addShown(
			makeShow(
				method->source() | map([](ref<const u32> method_) { return method_ == 0u; }),
				[tooltips_] { return makeCascadeRows(tooltips_); }
			)
		);
		addShown(
			makeShow(
				method->source() | map([](ref<const u32> method_) { return method_ == 1u; }),
				[] {
					auto rows = make_sptr<VerticalLayout>();
					rows->set<attr::BoxLayout::widthGrow>(1.F);
					rows->addChild(makeHint("Not designed yet."));
					return rows;
				}
			)
		);

		auto shadows = makeInputSegment(Vector<String> { "Off", "Static", "Dynamic" });
		shadows->setDefaultValue(SomeVal<u32>(2u));
		shadows->setValue(2u);
		section_.addChild(makeFluidRow("Shadows", shadows));

		/**/

		section_.addChild(makeHint("A list: add and remove rows at its end. A kept row keeps its value."));

		const auto layers = make_sptr<Signal<Vector<u32>>>(Vector<u32> { 1u, 2u });
		auto list = makeForEach(
			listOf(layers->source(), [](ref<const u32> layer_) { return layer_; }),
			[](ref<const u32> layer_, const auto&) -> sptr<Widget> {
				auto number = makeInputFloat();
				number->setValue(1.);
				return makeFluidRow(std::format("Layer {}", layer_), number);
			}
		);
		list->set<attr::FlexLayout::rowGap>(galleryGap);
		list->set<attr::BoxLayout::widthGrow>(1.F);
		section_.addChild(::hg::move(list));

		auto buttons = makeRow();
		buttons->addChild(
			makeKitButton(
				KitButtonOptions {
					.size = ButtonSize::eSmall,
					.label = "Add layer",
					.onClick = [layers] {
						auto next = layers->value();
						next.emplace_back(next.empty() ? 1u : next.back() + 1u);
						layers->set(::hg::move(next));
					}
				}
			)
		);
		buttons->addChild(
			makeKitButton(
				KitButtonOptions {
					.size = ButtonSize::eSmall,
					.label = "Remove layer",
					.onClick = [layers] {
						auto next = layers->value();
						if (not next.empty()) {
							next.pop_back();
							layers->set(::hg::move(next));
						}
					}
				}
			)
		);
		section_.addChild(::hg::move(buttons));
	}

	void addComponentTree(ref<VerticalLayout> section_) {
		const auto item = [](const u32 serial_, const u32 parent_, String label_) {
			auto result = ComponentTreeItem {};
			result.key.serial = static_cast<engine::acs::ComponentSerial>(serial_);
			result.parent = static_cast<engine::acs::ComponentSerial>(parent_);
			result.label = ::hg::move(label_);
			return result;
		};

		auto items = Vector<ComponentTreeItem> {};
		items.emplace_back(item(1u, 0u, "Root · Scene"));
		items.emplace_back(item(2u, 1u, "Lamp · Point Light"));
		items.emplace_back(item(3u, 1u, "Arm · Scene"));
		items.emplace_back(item(4u, 3u, "Hand · Mesh"));

		const auto shown = items[1].key;
		auto tree = makeComponentTree();
		tree->setItems(::hg::move(items), shown);
		section_.addChild(::hg::move(tree));
	}

	void addPanelHead(ref<VerticalLayout> section_, wptr<TooltipService> tooltips_) {
		const auto constant = [](const StringView text_) {
			auto read = [text = String { text_ }]() -> ref<const String> { return text; };
			return poll(::hg::move(read), PollRate::eHz4);
		};
		const auto flag = [](const bool value_) {
			auto read = [value_]() -> ref<const bool> {
				constexpr static auto states = std::array { false, true };
				return states[value_ ? 1uz : 0uz];
			};
			return poll(::hg::move(read), PollRate::eHz4);
		};
		section_.addChild(
			makePropertyHead(constant("Point Light"), constant("Actor"), flag(false), {}, tooltips_)
		);
		section_.addChild(
			makePropertyHead(constant("Point Light"), constant("Actor"), flag(true), {}, tooltips_)
		);
		section_.addChild(makeLockBar(flag(true), constant("Point Light")));

		section_.addChild(makeGalleryChips(2u, None, tooltips_));
		section_.addChild(makeGalleryChips(2u, Some(1u), tooltips_));

		auto folded = make_sptr<VerticalLayout>();
		folded->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, galleryNarrowRowWidth });
		folded->set<attr::BoxLayout::maxWidth>({ ReflowUnitType::eAbsolute, galleryNarrowRowWidth });
		folded->addChild(makeGalleryChips(6u, None, ::hg::move(tooltips_)));
		section_.addChild(::hg::move(folded));
	}

	sptr<Widget> makeGalleryChips(const u32 count_, const Opt<u32> shown_, wptr<TooltipService> tooltips_) {

		auto components = Vector<PropertyComponent> {};
		for (auto i = 0u; i < count_; ++i) {
			auto component = PropertyComponent {};
			component.key.serial = static_cast<engine::acs::ComponentSerial>(i + 1u);
			component.type = "Point Light";
			component.number = i == 0u ? 0u : i + 1u;
			components.emplace_back(::hg::move(component));
		}
		const auto shown = make_sptr<Signal<engine::acs::ComponentKey>>(
			shown_.has_value() ? components[*shown_].key : engine::acs::ComponentKey {}
		);

		auto samples = Vector<ComponentTreeItem> {};
		for (const auto& component : components) {
			samples.emplace_back(ComponentTreeItem { .key = component.key, .label = chipLabelOf(component) });
		}
		auto openTree = [state = make_sptr<ComponentTreePopup>(), shown, samples = ::hg::move(samples)](
			ref<const sptr<Widget>> chip_,
			ref<const sptr<Widget>>
		) {
			openSampleTree(
				state,
				chip_,
				samples,
				shown->value(),
				[shown](ref<const engine::acs::ComponentKey> key_) { ::hg::discard = shown->set(key_); }
			);
		};

		/* Signals hand their value over at once, the row is there with the gallery. */
		const auto constant = []<typename Value_>(Value_ value_) {
			return Signal<Value_> { ::hg::move(value_) }.source();
		};
		return makeComponentChips(
			{
				.components = constant(::hg::move(components)),
				.shown = shown->source(),
				.actorName = constant(String { "Lamp" }),
				.actorKey = constant(engine::acs::ComponentKey {}),
				.onShow = {},
				.openTree = ::hg::move(openTree),
				.tooltips = ::hg::move(tooltips_)
			}
		);
	}

	sptr<VerticalLayout> makeGallerySection(const StringView title_) {
		auto section = make_sptr<VerticalLayout>();
		section->set<attr::FlexLayout::rowGap>(galleryGap);
		section->addChild(makeCaption(title_));

		return section;
	}
}
