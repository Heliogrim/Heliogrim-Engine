#include "ActionButton.hpp"

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	/** Left mouse button id as the router reports it. */
	constexpr u32 leftButton = 1u;

	/** Space is not in Engine.Input's key table yet. */
	constexpr u32 spaceKey = 0x20u;
}

EventReply ActionButton::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	if (event_._button != leftButton) {
		return EventReply::unhandled();
	}
	Button::invokeOnMouseButtonDown(event_);
	return EventReply::consumed();
}

EventReply ActionButton::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	if (event_._button != leftButton) {
		return EventReply::unhandled();
	}
	Button::invokeOnMouseButtonUp(event_);
	// The click may tear this button down; copy the hook and touch nothing afterwards.
	if (const auto click = onClick) {
		click();
	}
	return EventReply::consumed();
}

EventReply ActionButton::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	if (event_._key != ::hg::engine::input::key::enter && event_._key != spaceKey) {
		return Button::invokeOnKeyDown(event_);
	}
	// The click may tear this button down; copy the hook and touch nothing afterwards.
	if (const auto click = onClick) {
		click();
	}
	return EventReply::handled();
}
