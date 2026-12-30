#include "ActionButton.hpp"

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

EventReply ActionButton::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	if (not isEnabled() || event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	Button::invokeOnMouseButtonDown(event_);
	return EventReply::consumed();
}

EventReply ActionButton::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	if (not isEnabled() || event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	const auto pressed = state().isPressed();
	Button::invokeOnMouseButtonUp(event_);

	// The click may tear this button down; copy the hook and touch nothing afterwards.
	if (const auto click = onClick; click && pressed) {
		click();
	}
	return EventReply::consumed();
}

EventReply ActionButton::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	if (not isEnabled()) {
		return EventReply::unhandled();
	}

	if (event_._key != ::hg::engine::input::key::enter && event_._key != ::hg::engine::input::key::space) {
		return Button::invokeOnKeyDown(event_);
	}

	// click may tear this button down; copy the hook and touch nothing afterwards.
	if (const auto click = onClick) {
		click();
	}
	return EventReply::handled();
}

bool ActionButton::isFocusable() const noexcept {
	return takesFocus && Button::isFocusable();
}
