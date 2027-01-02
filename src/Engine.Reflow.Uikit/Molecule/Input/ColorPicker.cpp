#include "ColorPicker.hpp"

#include "ColorArea.hpp"
#include "ColorBar.hpp"
#include "ColorSwatch.hpp"
#include "InputFloat.hpp"
#include "InputText.hpp"
#include "SegmentGroup.hpp"
#include "SliderField.hpp"
#include "SliderHandle.hpp"
#include "SliderTrack.hpp"
#include "TextEditInternal.hpp"
#include "TextEditSteps.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Atom/Layout/UniformGridLayout.hpp"
#include "../../Atom/Layout/VerticalLayout.hpp"
#include "../../Data/Show.hpp"
#include "../../Desc/Surface.hpp"
#include "../../Exp/ActionButton.hpp"
#include "../../Organism/Tooltip/TooltipContent.hpp"
#include "../../Organism/Tooltip/TooltipService.hpp"
#include "../Layout/Stack.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto eyedropperReason = std::string_view { "Not available yet." };

	[[nodiscard]] SharedPtr<uikit::Text> makeText(const StringView class_, const StringView text_);

	[[nodiscard]] SharedPtr<uikit::HorizontalLayout> makeRow();

	/** A column without gaps of its own, spacers give them */
	[[nodiscard]] SharedPtr<uikit::VerticalLayout> makeColumn();

	/** Insets a part by the padding of the class, a stack cuts no ring */
	[[nodiscard]] SharedPtr<uikit::Stack> makeInset(const StringView class_, SharedPtr<Widget> child_);

	/** An inset which takes the width of its column, also where no theme gives it one */
	[[nodiscard]] SharedPtr<uikit::Stack> makeRowInset(const StringView class_, SharedPtr<Widget> child_);

	// A number with or without its K, none for any other text
	[[nodiscard]] Opt<f64> parseKelvin(StringView text_) noexcept;

	// Any of what the parts show, as on black a tint changes no channel
	[[nodiscard]] bool differs(ref<const PickedColor> lhs_, ref<const PickedColor> rhs_) noexcept;
}

ColorPicker::ColorPicker(mref<SharedPtr<Widget>> content_, ColorPickerOptions options_) :
	InheritMeta(hg::move(content_), ReflowClassList {}, nullptr),
	_options(hg::move(options_)),
	_picked(math::dvec3 { 1., 1., 1. }),
	_before(1., 1., 1.),
	_keptBy(nullptr),
	_recentRevision(0u),
	_focusWaits(false) {}

ColorPicker::~ColorPicker() = default;

string ColorPicker::getTag() const noexcept {
	return std::format(R"(ColorPicker <{:#x}>)", reinterpret_cast<u64>(this));
}

ColorPicker::value_type ColorPicker::value() const noexcept {
	return _picked.linear();
}

void ColorPicker::open(ref<const math::dvec3> linear_) {
	const auto self = shared_from_this();

	// Without the copy the cancel of a drag or a scrub puts nothing back and sends nothing
	_kept = None;

	// Open text belongs to the colour before, and a commit of it would send that one
	for (const auto& page : _pages) {
		for (const auto& number : page.numbers) {
			if (number != nullptr) {
				// First, the cancel of a scrub brings typed text back
				number->endScrub(InputChangePhase::eCancel);
				TextEditSteps::dropEdit(*number);
			}
		}
	}

	TextEditSteps::dropEdit(*_hexField);
	TextEditSteps::dropEdit(*_kelvinField);
	settleEdit();

	// A channel which is not finite would stay in the colour through every later pick
	const auto finite = [](const f64 channel_) { return std::isfinite(channel_) ? channel_ : 0.; };
	_picked = PickedColor { math::dvec3 { finite(linear_.x), finite(linear_.y), finite(linear_.z) } };
	_before = _picked.linear();
	_beforeSwatch->setColor(_before);
	writeRecents();
	writeParts(nullptr);
}

void ColorPicker::setTab(const ColorPickerTab tab_) {
	_focusWaits = false;
	if (tab_ == tab()) {
		return;
	}

	// A listener of the cancel may drop the picker
	const auto self = shared_from_this();
	settleEdit();

	_tabs->select(static_cast<u32>(tab_));
	::hg::discard = _tab.set(tab_);
}

ColorPickerTab ColorPicker::tab() const noexcept {
	return _tab.value();
}

SharedPtr<uikit::ColorArea> ColorPicker::area() const noexcept {
	return _pages[static_cast<size_t>(tab())].area;
}

SharedPtr<uikit::SliderTrack> ColorPicker::bar() const noexcept {
	return _pages[static_cast<size_t>(tab())].bar;
}

SharedPtr<uikit::InputFloat> ColorPicker::number(const u32 index_) const noexcept {
	return _pages[static_cast<size_t>(tab())].numbers[index_];
}

SharedPtr<uikit::ColorSwatch> ColorPicker::before() const noexcept {
	return _beforeSwatch;
}

SharedPtr<uikit::ColorSwatch> ColorPicker::now() const noexcept {
	return _nowSwatch;
}

auto ColorPicker::recents() const noexcept
	-> ref<const std::array<SharedPtr<uikit::ColorSwatch>, uikit::RecentColors::capacity>> {
	return _recentSwatches;
}

SharedPtr<uikit::InputText> ColorPicker::hexField() const noexcept {
	return _hexField;
}

SharedPtr<uikit::InputText> ColorPicker::kelvinField() const noexcept {
	return _kelvinField;
}

SharedPtr<Widget> ColorPicker::entry() const noexcept {
	if (tab() == ColorPickerTab::eRgb) {
		const auto& red = _pages[static_cast<size_t>(ColorPickerTab::eRgb)].sliders[0u];
		return red != nullptr ? red->slider()->track()->handle(0u) : nullptr;
	}

	return area();
}

void ColorPicker::focusEntry() {
	focusNow();
}

bool ColorPicker::shouldTick() const noexcept {
	const auto wanted = wantedMessage();
	if (wanted.empty() == showsMessage() || (not wanted.empty() && wanted != _message->getText())) {
		return true;
	}

	return _focusWaits || (_options.recent != nullptr && _options.recent->revision() != _recentRevision);
}

void ColorPicker::tick() {
	if (_options.recent != nullptr && _options.recent->revision() != _recentRevision) {
		writeRecents();
	}

	writeMessage();

	if (_focusWaits) {
		focusNow();
	}
}

bool ColorPicker::isEditing() const noexcept {
	if (isHeld() || _hexField->isEditing() || _kelvinField->isEditing()) {
		return true;
	}

	return std::ranges::any_of(
		_pages,
		[](ref<const Page> page_) {
			return std::ranges::any_of(
				page_.numbers,
				[](ref<const SharedPtr<InputFloat>> number_) { return number_ != nullptr && number_->isEditing(); }
			);
		}
	);
}

void ColorPicker::settleEdit() {

	// A listener of what ends here may drop the picker
	const auto self = shared_from_this();
	for (const auto& page : _pages) {
		if (page.area != nullptr) {
			page.area->cancelDrag();
		}
		if (page.bar != nullptr) {
			page.bar->cancelDrag();
		}
		for (auto i = 0uz; i < page.numbers.size(); ++i) {
			if (page.sliders[i] != nullptr) {
				page.sliders[i]->settleEdit();

			} else if (page.numbers[i] != nullptr) {
				page.numbers[i]->settleEdit();
			}
		}
	}

	_hexField->settleEdit();
	_kelvinField->settleEdit();
}

ColorPicker::listen_handle_type ColorPicker::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

EventReply ColorPicker::invokeOnPreviewMouseButtonDown(ref<const MouseEvent> event_) {
	_focusWaits = false;
	if (event_._button == ::hg::engine::input::mouse::left) {
		commitTyped();
	}

	return InheritMeta::invokeOnPreviewMouseButtonDown(event_);
}

// A part applies its press before the focus leaves a field, so typed text has to be taken first
void ColorPicker::commitTyped() {

	const auto& page = _pages[static_cast<size_t>(tab())];
	const auto pressed = std::ranges::find_if(
		page.sliders,
		[](ref<const SharedPtr<SliderField>> field_) {
			return field_ != nullptr && field_->slider()->track()->state().isPressed();
		}
	);

	if (pressed == std::ranges::end(page.sliders) && not (page.area != nullptr && page.area->state().isPressed()) &&
		not (page.bar != nullptr && page.bar->state().isPressed())) {
		return;
	}

	// A listener of a commit may drop the picker
	const auto self = shared_from_this();
	TextEditSteps::commitEdit(*_hexField);
	TextEditSteps::commitEdit(*_kelvinField);
	for (auto i = 0uz; i < page.numbers.size(); ++i) {
		if (page.sliders[i] != nullptr) {
			// The pressed slider drops the open text of its own number
			if (pressed == std::ranges::end(page.sliders) || page.sliders[i] != *pressed) {
				TextEditSteps::commitEdit(*page.sliders[i]->number());
			}

		} else if (page.numbers[i] != nullptr) {
			TextEditSteps::commitEdit(*page.numbers[i]);
		}
	}
}

EventReply ColorPicker::invokeOnMouseButtonDown(ref<const MouseEvent>) {

	// A track only replies handled, and the focus of the outer reply would win over the one of its handle
	if (isHeld()) {
		return EventReply::unhandled();
	}

	auto focused = SharedPtr<Widget> {};
	auto widgets = Vector<SharedPtr<Widget>> { shared_from_this() };
	for (auto i = 0uz; i < widgets.size(); ++i) {
		const auto widget = widgets[i];
		// Text and number fields are focused by the router, which only does so if no reply asks for a focus
		if (i != 0uz && widget->state().isPressed() && widget->isFocusable()) {
			return EventReply::unhandled();
		}

		if (widget->state().isFocus()) {
			focused = widget;
		}

		const auto children = widget->children();
		widgets.insert(widgets.end(), children->begin(), children->end());
	}

	return EventReply::handled().withFocus(focused != nullptr ? focused : entry());
}

EventReply ColorPicker::invokeOnPreviewKeyDown(ref<const KeyboardEvent> event_) {

	const auto escapes = event_._key == ::hg::engine::input::key::escape;
	const auto enters = event_._key == ::hg::engine::input::key::enter
		|| event_._key == ::hg::engine::input::key::kpEnter;
	if ((not escapes && not enters) || isHeld()) {
		return EventResponse::eUnhandled;
	}

	// A listener may drop the picker
	const auto self = shared_from_this();
	auto passes = false;
	auto stays = false;
	const auto visit = [&](const auto& field_) {
		if (field_ == nullptr) {
			return;
		}

		// The key belongs to a scrub or to the composed text
		if (not field_->edit().composition().empty()) {
			passes = true;

		} else if (field_->isDirty() && (enters || field_->state().isFocus())) {
			// Enter also finds refused text which the focus has left
			if (escapes) {
				passes = true;

			} else {
				TextEditSteps::commitEdit(*field_);
				stays = stays || field_->isDirty();
			}
		}
	};

	for (const auto& page : _pages) {
		for (const auto& number : page.numbers) {
			if (number != nullptr && number->isScrubbing()) {
				return EventResponse::eUnhandled;
			}
		}
	}

	// Enter on a recent colour picks it
	if (enters && std::ranges::any_of(_recentSwatches, [](const auto& swatch_) { return swatch_->state().isFocus(); })) {
		return EventResponse::eUnhandled;
	}

	visit(_hexField);
	visit(_kelvinField);
	for (const auto& page : _pages) {
		std::ranges::for_each(page.numbers, visit);
	}

	if (passes) {
		return EventResponse::eUnhandled;
	}

	if (not stays) {
		emit(escapes ? InputChangePhase::eCancel : InputChangePhase::eCommit);
	}
	return EventResponse::eConsumed;
}

void ColorPicker::build(mref<SharedPtr<Widget>> layout_) {

	const auto layout = std::static_pointer_cast<VerticalLayout>(layout_);
	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };

	_tabs = makeSegmentGroup({ String { "Temperature" }, String { "RGB" }, String { "HSV" } });
	_tabs->onChange = [weak](const u32 index_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->setTab(static_cast<ColorPickerTab>(index_));
		}
	};
	// The surface of the picker lies under one column, which spans its whole width for the rings
	auto column = makeColumn();
	column->set<attr::BoxLayout::widthGrow>(1.F);
	auto root = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::colorPicker });
	root->set<attr::BoxLayout::widthGrow>(1.F);
	root->addChild(makeSpacer(UikitComponentNames::colorPicker));
	root->addChild(column);
	layout->addChild(root);

	column->addChild(makeInset(UikitComponentNames::colorPickerTabs, _tabs));

	// Ahead of the pages, which write the colour into it once they are built
	auto footer = buildFooter();

	for (const auto tab : { ColorPickerTab::eTemperature, ColorPickerTab::eRgb, ColorPickerTab::eHsv }) {
		auto shown = _tab.source() | map([tab](const ColorPickerTab now_) { return now_ == tab; });
		column->addChild(
			makeShow(
				hg::move(shown),
				[weak, tab]() -> SharedPtr<Widget> {
					if (const auto picker = weak.lock(); picker != nullptr) {
						return picker->buildPage(tab);
					}

					return make_sptr<VerticalLayout>();
				}
			)
		);
	}

	column->addChild(footer);
}

SharedPtr<Widget> ColorPicker::buildPage(const ColorPickerTab tab_) {

	// A Stack takes the size of its class from the theme, a VerticalLayout does not
	auto page = make_sptr<Stack>(ReflowClassList { UikitComponentNames::colorPickerPage });
	auto layout = makeColumn();
	page->addChild(layout);
	if (tab_ == ColorPickerTab::eRgb) {
		layout->addChild(makeSpacer(UikitComponentNames::colorPickerGapRows));
		buildSliders(layout);
		writeParts(nullptr);
		return page;
	}

	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };
	auto area = makeColorArea();
	auto bar = tab_ == ColorPickerTab::eTemperature ? makeKelvinBar() : makeHueBar();

	area->onMove = [weak, tab_](const math::dvec2 position_, const InputChangePhase phase_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->onAreaMove(tab_, position_, phase_);
		}
	};
	bar->onMove = [weak, tab_](const u32, const f64 position_, const InputChangePhase phase_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->onBarMove(tab_, position_, phase_);
		}
	};
	bar->onStep = [weak, tab_](const u32, const f64 steps_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			// One degree of hue, or a hundredth of the travel of the Kelvin bar
			const auto step = tab_ == ColorPickerTab::eHsv ? 1. / 360. : 0.01;
			const auto& moved = picker->_pages[static_cast<size_t>(tab_)].bar;
			picker->keyBar(tab_, moved->position(0u) + steps_ * step);
		}
	};
	bar->onEdge = [weak, tab_](const u32, const bool upper_) {
		if (const auto picker = weak.lock(); picker != nullptr) {
			picker->keyBar(tab_, upper_ ? 1. : 0.);
		}
	};

	layout->addChild(makeSpacer(UikitComponentNames::colorPickerGapTabs));
	layout->addChild(makeInset(UikitComponentNames::colorPickerInset, area));
	layout->addChild(makeSpacer(UikitComponentNames::colorPickerGapBar));
	layout->addChild(makeInset(UikitComponentNames::colorPickerRingInset, bar));
	_pages[static_cast<size_t>(tab_)].area = hg::move(area);
	_pages[static_cast<size_t>(tab_)].bar = hg::move(bar);

	if (tab_ == ColorPickerTab::eHsv) {
		layout->addChild(makeSpacer(UikitComponentNames::colorPickerGapNumbers));
		buildNumbers(layout);

	} else {
		auto captions = makeRow();
		captions->set<attr::FlexLayout::justify>(ReflowSpacing::eSpaceBetween);
		for (const auto caption : { "1900 K candle", "5600 K day", "10 000 K sky" }) {
			captions->addChild(makeText(UikitComponentNames::colorPickerCaption, caption));
		}
		layout->addChild(makeSpacer(UikitComponentNames::colorPickerGapCaption));
		layout->addChild(makeRowInset(UikitComponentNames::colorPickerInset, captions));
	}

	writeParts(nullptr);
	return page;
}

void ColorPicker::buildSliders(ref<const SharedPtr<VerticalLayout>> layout_) {

	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };
	auto& page = _pages[static_cast<size_t>(ColorPickerTab::eRgb)];

	const auto names = std::array { "R", "G", "B" };
	for (auto i = 0u; i < 3u; ++i) {
		auto field = makeSliderField();
		field->setLimits(0., 255.);
		field->setStep(1.);
		::hg::discard = field->onInputChange(
			[weak, i](ref<const InputChangeEvent> event_) {
				if (const auto picker = weak.lock(); picker != nullptr) {
					picker->onSliderField(i, event_.phase);
				}
				return EventResponse::eConsumed;
			}
		);

		auto row = makeRow();
		row->addChild(makeSpacer(UikitComponentNames::colorPickerGapRing));
		row->addChild(makeText(UikitComponentNames::colorPickerLabel, names[i]));
		row->addChild(makeSpacer(UikitComponentNames::colorPickerGapBesideRing));
		row->addChild(field);
		if (i > 0u) {
			layout_->addChild(makeSpacer(UikitComponentNames::colorPickerGapSliders));
		}
		layout_->addChild(makeInset(UikitComponentNames::colorPickerRingInset, row));

		page.numbers[i] = field->number();
		page.sliders[i] = hg::move(field);
	}
}

void ColorPicker::buildNumbers(ref<const SharedPtr<VerticalLayout>> layout_) {

	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };
	auto& page = _pages[static_cast<size_t>(ColorPickerTab::eHsv)];
	// Equal cells, so a field neither takes the width of its value nor moves with it
	auto grid = make_sptr<uikit::UniformGridLayout>();
	grid->set<attr::BoxLayout::widthGrow>(1.F);
	grid->set<attr::BoxLayout::padding>(Padding { 0.F });
	grid->set<attr::FlexLayout::colGap>(0.F);

	const auto names = std::array { "H", "S", "V" };
	const auto share = ReflowUnit { ReflowUnitType::eRelative, 1.F / static_cast<f32>(names.size()) };
	grid->set<attr::GridCell::cellMinWidth>(share);
	grid->set<attr::GridCell::cellMaxWidth>(share);
	for (auto i = 0u; i < 3u; ++i) {
		auto number = makeInputFloat();
		auto& data = number->getDataAttributes();
		::hg::discard = data.update<attr::InputData::limits>(math::dvec2 { 0., i == 0u ? 360. : 100. });
		// The numbers are whole, so a scrub moves in whole steps
		::hg::discard = data.update<attr::InputData::step>(1.);
		::hg::discard = number->onInputChange(
			[weak, i](ref<const InputChangeEvent> event_) {
				if (const auto picker = weak.lock(); picker != nullptr) {
					picker->onNumber(i, event_.phase);
				}
				return EventResponse::eConsumed;
			}
		);

		auto cell = makeRow();
		cell->addChild(makeText(UikitComponentNames::colorPickerLabel, names[i]));
		cell->addChild(makeSpacer(UikitComponentNames::colorPickerGapBesideRing));
		cell->addChild(number);
		cell->addChild(makeSpacer(UikitComponentNames::colorPickerGapBesideRing));
		grid->addChild(cell);
		cell->setParent(grid);
		page.numbers[i] = hg::move(number);
	}

	layout_->addChild(makeRowInset(UikitComponentNames::colorPickerNumbersInset, grid));
}

SharedPtr<Widget> ColorPicker::buildFooter() {

	const auto weak = wptr<ColorPicker> { std::static_pointer_cast<ColorPicker>(shared_from_this()) };
	auto footer = makeColumn();
	footer->set<attr::BoxLayout::widthGrow>(1.F);

	// One border surface over both, so there is no line in the middle
	auto halves = makeRow();
	_beforeSwatch = makeColorSwatch(UikitComponentNames::colorSwatchBefore);
	_nowSwatch = makeColorSwatch(UikitComponentNames::colorSwatchNow);
	_beforeSwatch->setColor(_before);
	_nowSwatch->setColor(_picked.linear());
	halves->addChild(_beforeSwatch);
	halves->addChild(_nowSwatch);

	auto pair = make_sptr<uikit::Stack>(ReflowClassList { UikitComponentNames::colorSwatchPair });
	pair->addChild(halves);
	pair->addChild(makeStateSurface(UikitComponentNames::colorSwatchPair));

	_hexField = makeInputText(UikitComponentNames::fieldMonoText);
	_hexField->check = [](const StringView text_) {
		return math::parseHexColor(text_).has_value() ? String {} : String { "Not a color, for example #FFE1BD." };
	};
	::hg::discard = _hexField->onInputChange(
		[weak](ref<const InputChangeEvent>) {
			if (const auto picker = weak.lock(); picker != nullptr) {
				picker->onHex();
			}
			return EventResponse::eConsumed;
		}
	);

	_kelvinField = makeInputText(UikitComponentNames::fieldMonoText);
	_kelvinField->setPlaceholder("Kelvin");
	_kelvinField->check = [](const StringView text_) {
		const auto kelvin = parseKelvin(text_);
		// Not a number fails both comparisons
		if (kelvin.has_value() && *kelvin >= math::minKelvin && *kelvin <= math::maxKelvin) {
			return String {};
		}

		return TextEditSteps::numberReason(
			std::format("{:.0f}", math::minKelvin),
			std::format("{:.0f} K", math::maxKelvin)
		);
	};
	::hg::discard = _kelvinField->onInputChange(
		[weak](ref<const InputChangeEvent>) {
			if (const auto picker = weak.lock(); picker != nullptr) {
				picker->onKelvin();
			}
			return EventResponse::eConsumed;
		}
	);
	writeTexts();

	footer->addChild(makeSpacer(UikitComponentNames::colorPickerGapSwatches));

	auto top = makeRow();
	top->addChild(makeSpacer(UikitComponentNames::colorPickerGapRing));
	top->addChild(pair);
	top->addChild(makeSpacer(UikitComponentNames::colorPickerGapBesideRing));
	// A field has no layout attributes of its own, so a column gives it the rest of the row
	auto grows = make_sptr<uikit::VerticalLayout>();
	grows->set<attr::BoxLayout::widthGrow>(1.F);
	grows->addChild(_hexField);
	top->addChild(grows);
	top->addChild(makeSpacer(UikitComponentNames::colorPickerGapBetweenRings));
	top->addChild(makeInset(UikitComponentNames::colorPickerKelvin, _kelvinField));
	footer->addChild(makeRowInset(UikitComponentNames::colorPickerRingInset, top));
	_message = make_sptr<uikit::Text>(ReflowClassList { UikitComponentNames::fieldRowMessage }, nullptr);
	_message->stateHost = _message;
	// Takes the width of the footer and no more, so a long message wraps
	auto messageColumn = makeColumn();
	messageColumn->set<attr::BoxLayout::widthGrow>(1.F);
	messageColumn->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 0.F });
	messageColumn->addChild(_message);
	_messageLine = makeRowInset(UikitComponentNames::colorPickerInset, hg::move(messageColumn));
	_messageSlot = makeColumn();
	_messageSlot->set<attr::BoxLayout::widthGrow>(1.F);
	footer->addChild(_messageSlot);

	footer->addChild(makeSpacer(UikitComponentNames::colorPickerGapRecent));

	auto heading = makeRow();
	heading->addChild(makeText(UikitComponentNames::colorPickerCaption, "RECENT"));
	footer->addChild(makeInset(UikitComponentNames::colorPickerInset, heading));
	footer->addChild(makeSpacer(UikitComponentNames::colorPickerGapRecents));

	auto bottom = makeRow();
	bottom->addChild(makeSpacer(UikitComponentNames::colorPickerGapRing));
	for (auto i = 0u; i < RecentColors::capacity; ++i) {
		auto swatch = makeColorSwatch(UikitComponentNames::colorSwatchRecent);
		swatch->onPick = [weak, i](const math::dvec3 color_) {
			if (const auto picker = weak.lock(); picker != nullptr) {
				picker->onRecent(i, color_);
			}
		};
		bottom->addChild(swatch);
		bottom->addChild(makeSpacer(UikitComponentNames::colorPickerGapBeside));
		_recentSwatches[i] = hg::move(swatch);
	}

	auto eyedropper = make_sptr<ActionButton>();
	eyedropper->set<attr::BoxLayout::widthShrink>(0.F);
	eyedropper->set<attr::BoxLayout::heightShrink>(0.F);
	eyedropper->addChild(makeStateSurface(UikitComponentNames::colorPickerEyedropper));
	if (_options.eyedropperIcon) {
		eyedropper->addChild(_options.eyedropperIcon(*eyedropper));
	}
	eyedropper->setEnabled(false);
	if (const auto tooltips = _options.tooltips.lock(); tooltips != nullptr) {
		tooltips->attach(eyedropper, TooltipContent { .text = String { eyedropperReason } });
	}
	bottom->addChild(eyedropper);
	footer->addChild(makeInset(UikitComponentNames::colorPickerRingInset, bottom));
	footer->addChild(makeSpacer(UikitComponentNames::colorPickerGapBottom));

	writeRecents();
	return footer;
}

void ColorPicker::focusNow() {
	const auto target = entry();
	// A hidden page is outside of the tree until the tick after its show, and so is an unmounted picker
	_focusWaits = target == nullptr || root() == nullptr || target->root() != root();
	if (_focusWaits) {
		return;
	}

	// The blur of another widget may drop the picker
	const auto self = shared_from_this();
	target->focus();
}

void ColorPicker::onAreaMove(const ColorPickerTab tab_, const math::dvec2 position_, const InputChangePhase phase_) {
	change(
		_pages[static_cast<size_t>(tab_)].area.get(),
		phase_,
		[this, position_] {
			const auto hsv = _picked.hsv();
			// Straight up and down keeps the tint
			if (position_.x == hsv.y) {
				_picked.setValue(position_.y);

			} else {
				_picked.setHsv({ hsv.x, position_.x, position_.y });
			}
		}
	);
}

void ColorPicker::onBarMove(const ColorPickerTab tab_, const f64 position_, const InputChangePhase phase_) {
	change(
		_pages[static_cast<size_t>(tab_)].bar.get(),
		phase_,
		[this, tab_, position_] {
			if (tab_ == ColorPickerTab::eTemperature) {
				_picked.pickTint(math::kelvinToLinear(kelvinAt(position_)));

			} else {
				const auto hsv = _picked.hsv();
				_picked.setHsv({ position_ * 360., hsv.y, hsv.z });
			}
		}
	);
}

void ColorPicker::keyBar(const ColorPickerTab tab_, const f64 position_) {
	const auto bar = _pages[static_cast<size_t>(tab_)].bar;
	const auto from = bar->position(0u);
	bar->setPosition(0u, position_);

	if (bar->position(0u) != from) {
		onBarMove(tab_, bar->position(0u), InputChangePhase::eCommit);
	}
}

void ColorPicker::onSliderField(const u32 index_, const InputChangePhase phase_) {
	const auto field = _pages[static_cast<size_t>(ColorPickerTab::eRgb)].sliders[index_];
	change(
		field.get(),
		phase_,
		[this, &field, index_] {
			auto linear = _picked.linear();
			const auto next = std::round(field->value());
			// The others keep their exact values, not the ones shown
			if (next != std::round(math::linearToSrgb(linear)[index_] * 255.)) {
				linear[index_] = math::srgbToLinear(next / 255.);
				_picked.setLinear(linear);
			}
		}
	);

	// Numbers are whole. Past setValue(), which cancels a drag of the slider
	const auto shown = std::round(field->value()) + 0.;
	::hg::discard = field->getDataAttributes().update<attr::InputData::value>(shown);
	field->number()->setValue(shown);
}

void ColorPicker::onNumber(const u32 index_, const InputChangePhase phase_) {
	const auto number = _pages[static_cast<size_t>(ColorPickerTab::eHsv)].numbers[index_];
	change(
		number.get(),
		phase_,
		[this, &number, index_] {
			auto hsv = _picked.hsv();
			const auto scale = index_ == 0u ? 1. : 100.;
			const auto next = std::round(number->value());
			if (next == std::round(hsv[index_] * scale)) {
				return;
			}

			if (index_ == 2u) {
				_picked.setValue(next / scale);

			} else {
				hsv[index_] = next / scale;
				_picked.setHsv(hsv);
			}
		}
	);
	number->setValue(std::round(number->value()) + 0.);
}

void ColorPicker::onRecent(const u32 index_, ref<const math::dvec3> color_) {
	// A copy, as the swatch is written over while the colour is applied
	const auto picked = color_;
	change(
		_recentSwatches[index_].get(),
		InputChangePhase::eCommit,
		[this, picked] { _picked.pickTint(picked); }
	);
}

void ColorPicker::onHex() {
	const auto self = shared_from_this();
	const auto typed = math::parseHexColor(_hexField->value());

	// The shown text stands for its exact colour, not for the rounded one it spells
	const auto shown = math::formatHexColor(math::linearToSrgb(_picked.linear()));
	if (typed.has_value() && math::formatHexColor(*typed) != shown) {
		change(
			_hexField.get(),
			InputChangePhase::eCommit,
			[this, &typed] { _picked.setLinear(math::srgbToLinear(*typed)); }
		);
	}

	writeTexts();
}

void ColorPicker::onKelvin() {
	const auto self = shared_from_this();
	const auto typed = parseKelvin(_kelvinField->value());
	const auto shown = math::shownKelvin(_picked.linear());
	if (typed.has_value() && (not shown.has_value() || *typed != *shown)) {
		change(
			_kelvinField.get(),
			InputChangePhase::eCommit,
			[this, &typed] { _picked.pickTint(math::kelvinToLinear(*typed)); }
		);
	}

	writeTexts();
}

void ColorPicker::change(const ptr<const Widget> part_, const InputChangePhase phase_, FnRef<void()> apply_) {

	// Held, as a listener may drop the picker
	const auto self = shared_from_this();

	if (phase_ == InputChangePhase::eCancel) {
		auto restores = _kept.has_value() && _keptBy == part_;
		if (restores) {
			const auto dragged = _picked;
			_picked = *_kept;
			_kept = None;
			restores = differs(dragged, _picked);
		}

		// The part has moved back to the start of its drag, even if it does not own the kept copy
		writeParts(nullptr);
		if (restores) {
			emit(InputChangePhase::eLive);
		}
		return;
	}

	if (phase_ == InputChangePhase::eCommit && _kept.has_value() && _keptBy == part_) {
		// The end of a drag, every position of which was applied
		_kept = None;
		return;
	}

	// A part whose release got lost gives the copy up to the next one
	if (phase_ == InputChangePhase::eLive && (not _kept.has_value() || _keptBy != part_)) {
		_kept = _picked;
		_keptBy = part_;
	}

	const auto before = _picked;
	apply_();

	// On black a new tint changes no channel
	if (differs(_picked, before)) {
		writeParts(part_);
		emit(InputChangePhase::eLive);
	}
}

bool ColorPicker::isHeld() const noexcept {
	return std::ranges::any_of(
		_pages,
		[](ref<const Page> page_) {
			if ((page_.area != nullptr && page_.area->isHeld()) || (page_.bar != nullptr && page_.bar->isHeld())) {
				return true;
			}

			return std::ranges::any_of(
				page_.sliders,
				[](ref<const SharedPtr<SliderField>> field_) {
					return field_ != nullptr && field_->slider()->track()->isHeld();
				}
			);
		}
	);
}

void ColorPicker::writeParts(const ptr<const Widget> skip_) {

	const auto hsv = _picked.hsv();
	const auto kelvin = math::kelvinOf(_picked.tint());

	const auto srgb = math::linearToSrgb(_picked.linear());
	_nowSwatch->setColor(_picked.linear());
	writeTexts();

	for (auto i = 0uz; i < _pages.size(); ++i) {
		const auto& [area, bar, sliders, numbers] = _pages[i];

		for (auto n = 0u; n < 3u; ++n) {
			if (sliders[n] != nullptr) {
				if (sliders[n].get() != skip_) {
					sliders[n]->setValue(std::round(srgb[n] * 255.) + 0.);
				}

			} else if (numbers[n] != nullptr && numbers[n].get() != skip_) {
				numbers[n]->setValue(std::round(hsv[n] * (n == 0u ? 1. : 100.)));
			}
		}

		if (area != nullptr) {
			area->setHue(hsv.x);
			if (area.get() != skip_) {
				area->setAreaPosition({ hsv.y, hsv.z });
			}
		}

		if (bar == nullptr || bar.get() == skip_) {
			continue;
		}

		if (static_cast<ColorPickerTab>(i) == ColorPickerTab::eHsv) {
			bar->setPosition(0u, hsv.x / 360.);

		} else if (kelvin.has_value()) {
			bar->setPosition(0u, kelvinPosition(*kelvin));
		}
	}
}

void ColorPicker::writeTexts() {
	_hexField->setValue(math::formatHexColor(math::linearToSrgb(_picked.linear())));

	const auto kelvin = math::shownKelvin(_picked.linear());
	_kelvinField->setValue(kelvin.has_value() ? std::format("{:.0f} K", *kelvin) : String {});
}

StringView ColorPicker::wantedMessage() const noexcept {
	if (const auto message = _hexField->message(); not message.empty()) {
		return message;
	}

	if (const auto message = _kelvinField->message(); not message.empty()) {
		return message;
	}

	for (const auto& number : _pages[static_cast<size_t>(tab())].numbers) {
		if (number != nullptr && not number->message().empty()) {
			return number->message();
		}
	}
	return {};
}

bool ColorPicker::showsMessage() const noexcept {
	return not _messageSlot->children()->empty();
}

void ColorPicker::writeMessage() {
	const auto wanted = wantedMessage();

	// An empty message is no child, so it takes no space
	if (wanted.empty()) {
		if (showsMessage()) {
			_messageSlot->removeChild(_messageLine);
		}
		return;
	}

	_message->setText(String { wanted });
	if (not showsMessage()) {
		_messageSlot->addChild(_messageLine);
	}
}

void ColorPicker::writeRecents() {
	auto colors = std::span<const math::dvec3> {};
	if (_options.recent != nullptr) {
		colors = _options.recent->colors();
		_recentRevision = _options.recent->revision();
	}

	for (auto i = 0uz; i < _recentSwatches.size(); ++i) {
		_recentSwatches[i]->setColor(i < colors.size() ? SomeVal<math::dvec3>(colors[i]) : None);
	}
}

void ColorPicker::emit(const InputChangePhase phase_) {
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this(), phase_ });
}

/**/

SharedPtr<uikit::ColorPicker> uikit::makeColorPicker(ColorPickerOptions options_) {

	auto layout = make_sptr<VerticalLayout>(ReflowClassList { UikitComponentNames::colorPicker }, nullptr);
	auto picker = make_sptr<uikit::ColorPicker>(clone(layout), hg::move(options_));

	layout->setParent(picker);
	picker->build(hg::move(layout));

	return picker;
}

/**/

namespace {
	SharedPtr<uikit::Text> makeText(const StringView class_, const StringView text_) {
		auto text = make_sptr<uikit::Text>(ReflowClassList { class_ }, nullptr);
		text->setText(String { text_ });
		return text;
	}

	SharedPtr<uikit::HorizontalLayout> makeRow() {
		auto row = make_sptr<uikit::HorizontalLayout>();
		row->set<attr::BoxLayout::widthGrow>(1.F);
		row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
		row->set<attr::FlexLayout::colGap>(0.F);
		return row;
	}

	SharedPtr<uikit::VerticalLayout> makeColumn() {
		auto column = make_sptr<uikit::VerticalLayout>();
		column->set<attr::FlexLayout::rowGap>(0.F);
		return column;
	}

	SharedPtr<uikit::Stack> makeInset(const StringView class_, SharedPtr<Widget> child_) {
		auto inset = make_sptr<uikit::Stack>(ReflowClassList { class_ });
		inset->addChild(hg::move(child_));
		return inset;
	}

	SharedPtr<uikit::Stack> makeRowInset(const StringView class_, SharedPtr<Widget> child_) {
		auto inset = makeInset(class_, hg::move(child_));
		inset->set<attr::BoxLayout::widthGrow>(1.F);
		return inset;
	}

	Opt<f64> parseKelvin(StringView text_) noexcept {
		text_ = trimmed(text_, " ");
		if (text_.ends_with('K') || text_.ends_with('k')) {
			text_.remove_suffix(1uz);
			text_ = trimmed(text_, " ");
		}

		// An empty text parses as zero
		return parseNumber<f64>(text_);
	}

	bool differs(ref<const PickedColor> lhs_, ref<const PickedColor> rhs_) noexcept {
		return lhs_.linear() != rhs_.linear() || lhs_.tint() != rhs_.tint() || lhs_.hsv() != rhs_.hsv();
	}
}
