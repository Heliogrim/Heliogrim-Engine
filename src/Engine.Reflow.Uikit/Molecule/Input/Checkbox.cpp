#include "Checkbox.hpp"

#include "../../UikitComponentNames.hpp"
#include "../../Atom/Text.hpp"
#include "../../Desc/Surface.hpp"
#include "../Layout/Stack.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] StringView glyphKey(uikit::CheckboxStyle style_, uikit::CheckState state_);
}

uikit::Checkbox::Checkbox(const CheckboxStyle style_, const CheckState state_) :
	HorizontalLayout(),
	_style(style_),
	_checked(state_),
	_box(),
	_glyph(),
	_label() {}

uikit::Checkbox::~Checkbox() = default;

string uikit::Checkbox::getTag() const noexcept {
	return std::format(R"(Checkbox <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::Checkbox::isFocusable() const noexcept {
	return not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::Checkbox::setState(const CheckState state_) {
	_checked = state_;
	setStyleState(InteractiveStateFlagBits::eSelected, _checked != CheckState::eOff);
	refresh();
}

uikit::CheckState uikit::Checkbox::state() const noexcept {
	return _checked;
}

void uikit::Checkbox::setEnabled(const bool enabled_) {
	setStyleState(InteractiveStateFlagBits::eDisable, not enabled_);
	refresh();
}

void uikit::Checkbox::onStyleStatesChanged() {
	HorizontalLayout::onStyleStatesChanged();
	refresh();
}

EventReply uikit::Checkbox::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (not isFocusable() || event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	toggle();
	return EventReply::consumed();
}

EventReply uikit::Checkbox::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (not isFocusable() || event_._key != ::hg::engine::input::key::space) {
		return EventResponse::eUnhandled;
	}

	toggle();
	return EventReply::consumed();
}

void uikit::Checkbox::build(String label_, wptr<const Widget> self_) {
	set<attr::BoxLayout::widthShrink>(0.F);
	set<attr::BoxLayout::heightShrink>(0.F);
	set<attr::FlexLayout::colGap>(0.F);
	set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	auto box = make_sptr<Stack>(ReflowClassList { UikitComponentNames::checkboxBox });
	box->set<attr::BoxLayout::widthShrink>(0.F);
	box->set<attr::BoxLayout::heightShrink>(0.F);

	_box = make_sptr<Surface>();
	_box->component = String { _style == CheckboxStyle::eLamp ? UikitComponentNames::checkboxLamp : UikitComponentNames::checkboxTick };
	_box->stateHost = this;
	box->addChild(_box);

	_glyph = make_sptr<Surface>();
	_glyph->stateHost = this;
	box->addChild(_glyph);
	addChild(::hg::move(box));

	if (not label_.empty()) {
		auto gap = make_sptr<Surface>();
		gap->component = String { UikitComponentNames::checkboxGap };
		addChild(::hg::move(gap));

		_label = make_sptr<Text>(ReflowClassList { UikitComponentNames::checkboxText }, nullptr);
		_label->setText(::hg::move(label_));
		_label->stateHost = ::hg::move(self_);
		addChild(_label);
	}

	setStyleState(InteractiveStateFlagBits::eSelected, _checked != CheckState::eOff);
	refresh();
}

void uikit::Checkbox::refresh() {

	if (_glyph == nullptr) {
		return;
	}

	// A plain layout does not forward state changes, so the parts restyle here; the glyph component follows the state.
	_glyph->component = String { glyphKey(_style, _checked) };
	_box->cascadeContextChange(true);
	_glyph->cascadeContextChange(true);

	if (_label != nullptr) {
		_label->onStyleStatesChanged();
	}
}

void uikit::Checkbox::toggle() {
	setState(_checked == CheckState::eOn ? CheckState::eOff : CheckState::eOn);

	if (const auto hook = onChange) {
		hook(_checked);
	}
}

SharedPtr<uikit::Checkbox> uikit::makeCheckbox(const CheckboxStyle style_, String label_, const CheckState state_) {
	auto checkbox = make_sptr<Checkbox>(style_, state_);
	checkbox->build(::hg::move(label_), checkbox);
	return checkbox;
}

/**/

namespace {
	[[nodiscard]] StringView glyphKey(const uikit::CheckboxStyle style_, const uikit::CheckState state_) {

		if (state_ == uikit::CheckState::eOff) {
			return uikit::UikitComponentNames::checkboxGlyphOff;

		} else if (state_ == uikit::CheckState::eMixed) {
			return uikit::UikitComponentNames::checkboxMixed;

		} else if (style_ == uikit::CheckboxStyle::eLamp) {
			return uikit::UikitComponentNames::checkboxLampOn;

		} else if (style_ == uikit::CheckboxStyle::eTick) {
			return uikit::UikitComponentNames::checkboxTickOn;

		} else {
			std::unreachable();
		}
	}
}
