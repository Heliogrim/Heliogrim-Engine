#include "Toggle.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Layout/HorizontalLayout.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

uikit::Toggle::Toggle(const bool on_) :
	InheritMeta(ReflowClassList { UikitComponentNames::toggleHost }),
	_on(on_),
	_mixed(false),
	_blank(false),
	_track(),
	_knob(),
	_row() {}

uikit::Toggle::~Toggle() = default;

void uikit::Toggle::build() {
	set<attr::BoxLayout::widthShrink>(0.F);
	set<attr::BoxLayout::heightShrink>(0.F);

	_track = make_sptr<Surface>();
	_track->component = String { UikitComponentNames::toggleTrack };
	_track->stateHost = this;
	addChild(_track);

	_row = make_sptr<HorizontalLayout>();
	_row->set<attr::BoxLayout::widthGrow>(1.F);
	_row->set<attr::BoxLayout::heightGrow>(1.F);
	_row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	_row->set<attr::FlexLayout::colGap>(0.F);
	_row->addChild(makeSpacer(UikitComponentNames::togglePad));

	_knob = make_sptr<Surface>();
	_knob->component = String { UikitComponentNames::toggleKnob };
	_knob->stateHost = this;
	_row->addChild(_knob);
	_row->addChild(makeSpacer(UikitComponentNames::togglePad));
	addChild(_row);

	apply();
}

string uikit::Toggle::getTag() const noexcept {
	return std::format(R"(Toggle <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::Toggle::isFocusable() const noexcept {
	return not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::Toggle::setOn(const bool on_) {
	if (_on != on_) {
		_on = on_;
		apply();
	}
}

bool uikit::Toggle::isOn() const noexcept {
	return _on;
}

void uikit::Toggle::setMixed(const bool mixed_) {
	if (_mixed != mixed_) {
		_mixed = mixed_;
		apply();
	}
}

void uikit::Toggle::setBlank(const bool blank_) {
	if (_blank != blank_) {
		_blank = blank_;
		apply();
	}
}

void uikit::Toggle::setEnabled(const bool enabled_) {
	setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);
	refresh();
}

void uikit::Toggle::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();
	refresh();
}

EventReply uikit::Toggle::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (not isFocusable() || event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	flip();
	return EventReply::consumed();
}

EventReply uikit::Toggle::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not isFocusable() || event_._key != ::hg::engine::input::key::space) {
		return EventResponse::eUnhandled;
	}

	flip();
	return EventReply::consumed();
}

void uikit::Toggle::apply() {
	setStyleState(InteractiveStateFlagBits::eSelected, _on && not _mixed && not _blank);
	refresh();
}

void uikit::Toggle::refresh() {

	if (_row == nullptr) {
		return;
	}

	// A plain stack does not forward state changes, so the parts restyle here; the track layout moves the knob.
	_knob->component = String {
		_blank ? UikitComponentNames::checkboxGlyphOff :
		_mixed ? UikitComponentNames::checkboxMixed :
		UikitComponentNames::toggleKnob
	};
	// Between the two equal pads is the middle
	_row->set<attr::FlexLayout::justify>(
		_mixed ? ReflowSpacing::eSpaceBetween : _on ? ReflowSpacing::eEnd : ReflowSpacing::eStart
	);
	_track->cascadeContextChange(true);
	_knob->cascadeContextChange(true);
}

void uikit::Toggle::flip() {
	const auto next = _mixed || not _on;
	setMixed(false);
	setOn(next);

	if (const auto hook = onChange) {
		hook(_on);
	}
}

SharedPtr<uikit::Toggle> uikit::makeToggle(const bool on_) {
	auto toggle = make_sptr<Toggle>(on_);
	toggle->build();
	return toggle;
}
