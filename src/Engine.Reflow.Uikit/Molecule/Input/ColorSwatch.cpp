#include "ColorSwatch.hpp"

#include "OpaqueColor.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

uikit::ColorSwatch::ColorSwatch(const StringView component_) :
	InheritMeta(),
	_component(component_),
	_color(),
	_surface(),
	onPick() {
	// The list must get a view, the theme skips an entry which is held as a `String`
	_staticClassList.add(StringView { _component });
}

uikit::ColorSwatch::~ColorSwatch() = default;

string uikit::ColorSwatch::getTag() const noexcept {
	return std::format(R"(ColorSwatch <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::ColorSwatch::isFocusable() const noexcept {
	return isPickable();
}

void uikit::ColorSwatch::setColor(ref<const Opt<math::dvec3>> linear_) {
	// By order, NaN has to equal itself
	const auto same = [](const f64 lhs_, const f64 rhs_) { return std::is_eq(std::strong_order(lhs_, rhs_)); };
	if (_color.has_value() == linear_.has_value() && (not linear_.has_value() ||
		(same(_color->x, linear_->x) && same(_color->y, linear_->y) && same(_color->z, linear_->z)))) {
		return;
	}

	_color = linear_;
	paint();
}

Opt<math::dvec3> uikit::ColorSwatch::color() const noexcept {
	return _color;
}

void uikit::ColorSwatch::onStyleStatesChanged() {
	Stack::onStyleStatesChanged();
	// The surface draws the ring of this swatch, and a Stack does not tell its children
	_surface->onStyleStatesChanged();
}

EventReply uikit::ColorSwatch::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	if (not isPickable() || event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	return EventReply::consumed();
}

EventReply uikit::ColorSwatch::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	if (not isPickable() || event_._button != ::hg::engine::input::mouse::left) {
		return EventReply::unhandled();
	}

	// Last, the handler may drop the widget
	if (state().isPressed()) {
		pick();
	}
	return EventReply::consumed();
}

EventReply uikit::ColorSwatch::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	const auto key = event_._key;
	if (not isPickable() || (key != ::hg::engine::input::key::enter && key != ::hg::engine::input::key::kpEnter &&
		key != ::hg::engine::input::key::space)) {
		return EventReply::unhandled();
	}

	// Last, the handler may drop the widget
	pick();
	return EventReply::handled();
}

void uikit::ColorSwatch::build() {
	_surface = makeStateSurface(_component);
	addChild(_surface);
}

void uikit::ColorSwatch::paint() {
	_surface->instance = {};
	if (_color.has_value()) {
		_surface->component = _component;
		_surface->instance.with<attr::PaintStyle::tint>(opaqueColor(math::linearToSrgb(*_color)));

	} else {
		_surface->component = String { UikitComponentNames::colorSwatchEmpty };
	}
	_surface->onStyleStatesChanged();
}

bool uikit::ColorSwatch::isPickable() const noexcept {
	return onPick && _color.has_value() && not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::ColorSwatch::pick() {
	const auto self = shared_from_this();
	const auto value = *_color;
	// A copy, the handler may replace itself
	if (const auto hook = onPick) {
		hook(value);
	}
}

SharedPtr<uikit::ColorSwatch> uikit::makeColorSwatch(const StringView component_) {
	auto swatch = make_sptr<ColorSwatch>(component_);
	swatch->build();
	// Starts as the empty well
	swatch->paint();
	return swatch;
}
