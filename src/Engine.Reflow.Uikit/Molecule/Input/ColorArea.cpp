#include "ColorArea.hpp"

#include "OpaqueColor.hpp"
#include "TextEditInternal.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/GradientPaint.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] math::dvec2 unit(ref<const math::dvec2> position_) noexcept;
}

/**/

uikit::ColorArea::ColorArea() :
	InheritMeta(ReflowClassList { UikitComponentNames::colorArea }),
	_position(0., 0.),
	_hue(0.),
	_drag(),
	_locked(false),
	_huePaint(),
	_handle(),
	onMove() {}

uikit::ColorArea::~ColorArea() = default;

string uikit::ColorArea::getTag() const noexcept {
	return std::format(R"(ColorArea <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::ColorArea::isFocusable() const noexcept {
	return not (styleStates() & InteractiveStateFlagBits::eDisable) && not _locked;
}

void uikit::ColorArea::setAreaPosition(ref<const math::dvec2> position_) {
	moveTo(unit(position_));
}

math::dvec2 uikit::ColorArea::areaPosition() const noexcept {
	return _position;
}

void uikit::ColorArea::setHue(const f64 degrees_) {
	const auto hue = std::isfinite(degrees_) ? degrees_ : 0.;
	if (hue != _hue) {
		_hue = hue;
		paintHue();
		paintHandle();
	}
}

void uikit::ColorArea::setLocked(const bool locked_) {
	_locked = locked_;
	if (locked_) {
		// Last, the handler may drop the widget
		cancelDrag();
	}
}

bool uikit::ColorArea::isHeld() const noexcept {
	return _drag.has_value();
}

bool uikit::ColorArea::isDragging() const noexcept {
	return _drag.has_value() && _drag->isActive();
}

void uikit::ColorArea::cancelDrag() {
	endDrag(false);
}

void uikit::ColorArea::onStyleStatesChanged() {

	Stack::onStyleStatesChanged();
	// The surfaces draw by these states, and a Stack does not tell its children
	for (const auto& child : *children()) {
		child->onStyleStatesChanged();
	}
	paintHandle();

	// Last, the handler may drop the widget
	if (styleStates() & InteractiveStateFlagBits::eDisable) {
		cancelDrag();
	}
}

void uikit::ColorArea::applyLayout(ref<ReflowState> state_) {

	const auto [offset, size] = innerBox();
	const auto place = [&](ref<const sptr<Widget>> child_, const math::vec2 offset_, const math::vec2 size_) {
		const auto childState = state_.getStateOf(child_);
		childState->layoutOffset = offset_;
		childState->layoutSize = size_;
	};

	/**/

	const auto children = this->children();
	place((*children)[0], offset, size);
	place((*children)[1], offset, size);

	const auto handle = _handle->getLayoutState().computeSize;
	const auto centre = math::vec2 {
		offset.x + size.x * static_cast<f32>(_position.x),
		offset.y + size.y * static_cast<f32>(1. - _position.y)
	};
	place(_handle, math::vec2 { centre.x - handle.x / 2.F, centre.y - handle.y / 2.F }, handle);
}

EventReply uikit::ColorArea::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	// A press over a drag means its release was lost; the handler of the eCancel may drop or disable the area
	const auto self = shared_from_this();
	cancelDrag();

	const auto [offset, size] = innerBox();
	if ((styleStates() & InteractiveStateFlagBits::eDisable) || _locked ||
		size.x <= 0.F || size.y <= 0.F || root() == nullptr
	) {
		return EventResponse::eUnhandled;
	}

	const auto x = static_cast<f32>(event_._pointer.x);
	const auto y = static_cast<f32>(event_._pointer.y);
	_drag = Some(SliderGesture {});
	_drag->press({ x, -y });

	const auto handle = _handle->getLayoutState().computeSize;
	const auto fromCentreX = x - (offset.x + size.x * static_cast<f32>(_position.x));
	const auto fromCentreY = y - (offset.y + size.y * static_cast<f32>(1. - _position.y));

	if (std::abs(fromCentreX) > handle.x / 2.F || std::abs(fromCentreY) > handle.y / 2.F) {
		// Beside the handle: its centre jumps to the mouse and the drag is on
		const auto to = math::dvec2 {
			static_cast<f64>(x - offset.x) / static_cast<f64>(size.x),
			1. - static_cast<f64>(y - offset.y) / static_cast<f64>(size.y)
		};
		_drag->jump(_position, to, event_._modifier);
		moveDragged(to);

		// The handler of the jump ended the gesture, e.g. by disabling the area
		if (not _drag.has_value()) {
			return EventReply::consumed();
		}
	}

	return EventReply::consumed().withCapture().withFocus(self);
}

EventReply uikit::ColorArea::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left || not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	endDrag(true);
	return EventReply::handled();
}

EventReply uikit::ColorArea::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	if (not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	if ((event_._button & ::hg::engine::input::mouse::left) == 0u) {
		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	const auto size = innerBox().second;
	const auto target = _drag->move(
		{ static_cast<f32>(event_._pointer.x), -static_cast<f32>(event_._pointer.y) },
		_position,
		size,
		event_._modifier
	);

	// Without room the handle stays
	if (target.has_value() && size.x > 0.F && size.y > 0.F) {
		moveDragged(*target);
	}

	return EventResponse::eConsumed;
}

EventReply uikit::ColorArea::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	// A press owns the keyboard, a step would cut into its gesture
	if (_drag.has_value()) {
		if (event_._key != input::key::escape) {
			return EventReply::consumed();
		}

		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	if (_locked || (styleStates() & InteractiveStateFlagBits::eDisable)) {
		return EventResponse::eUnhandled;
	}

	const auto step = 0.01 * scrubFactor(event_._modifier);
	auto next = _position;

	switch (event_._key) {
		case input::key::right: next.x += step;
			break;
		case input::key::left: next.x -= step;
			break;
		case input::key::up: next.y += step;
			break;
		case input::key::down: next.y -= step;
			break;
		case input::key::pageUp: next.y += 0.1;
			break;
		case input::key::pageDown: next.y -= 0.1;
			break;
		case input::key::home: next.x = 0.;
			break;
		case input::key::end: next.x = 1.;
			break;
		default: return EventResponse::eUnhandled;
	}

	next = unit(next);
	if (next != _position) {
		moveTo(next);
		emit(next, InputChangePhase::eCommit);
	}
	return EventReply::consumed();
}

EventReply uikit::ColorArea::invokeOnBlur(ref<const FocusEvent> event_) {
	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	cancelDrag();
	return Stack::invokeOnBlur(event_);
}

void uikit::ColorArea::build() {

	_huePaint = makeGradientPaint(UikitComponentNames::colorAreaHue, ReflowAxis::eXAxis);
	paintHue();
	addChild(_huePaint);

	// Clear to black downwards, over the hue
	auto shade = makeGradientPaint(UikitComponentNames::colorAreaShade, ReflowAxis::eYAxis);
	auto stops = Vector<engine::color> {};
	stops.emplace_back(engine::color { 0.F, 0.F, 0.F, 0.F });
	stops.emplace_back(engine::color { 0.F, 0.F, 0.F, 255.F });
	shade->setStops(::hg::move(stops));
	addChild(::hg::move(shade));

	_handle = makeStateSurface(UikitComponentNames::colorAreaHandle);
	addChild(_handle);
	paintHandle();
}

void uikit::ColorArea::paintHue() {

	auto stops = Vector<engine::color> {};
	stops.emplace_back(engine::color { 255.F, 255.F, 255.F, 255.F });
	stops.emplace_back(opaqueColor(math::hsvToRgb(math::dvec3 { _hue, 1., 1. })));
	_huePaint->setStops(::hg::move(stops));
}

void uikit::ColorArea::paintHandle() {
	// The colour it picks, a disabled one goes back to its style
	_handle->instance = {};
	if (not (styleStates() & InteractiveStateFlagBits::eDisable)) {
		_handle->instance.with<attr::PaintStyle::tint>(
			opaqueColor(math::hsvToRgb(math::dvec3 { _hue, _position.x, _position.y }))
		);
	}
	_handle->onStyleStatesChanged();
}

std::pair<math::vec2, math::vec2> uikit::ColorArea::innerBox() const noexcept {
	const auto& layout = getLayoutAttributes();
	return {
		layout::outerToInnerOffset(layout, getLayoutState().layoutOffset),
		layout::outerToInnerSize(layout, getLayoutState().layoutSize)
	};
}

void uikit::ColorArea::moveTo(ref<const math::dvec2> position_) {
	if (_position != position_) {
		_position = position_;
		paintHandle();
		markAsPending(true, true);
	}
}

void uikit::ColorArea::moveDragged(ref<const math::dvec2> position_) {

	const auto next = unit(position_);
	if (next == _position) {
		return;
	}

	moveTo(next);
	_drag->markLive();
	emit(next, InputChangePhase::eLive);
}

void uikit::ColorArea::endDrag(const bool commit_) {

	if (not _drag.has_value()) {
		return;
	}

	// Closed before the handler runs, which may start over or cancel
	const auto drag = *_drag;
	_drag = None;

	if (not drag.isLive()) {
		return;
	}

	const auto start = drag.start();
	if (commit_ && _position != start) {
		emit(_position, InputChangePhase::eCommit);
		return;
	}

	moveTo(start);
	emit(start, InputChangePhase::eCancel);
}

void uikit::ColorArea::emit(const math::dvec2 position_, const InputChangePhase phase_) {

	// The owner may drop the widget in its handler
	const auto self = shared_from_this();
	if (const auto hook = onMove) {
		hook(position_, phase_);
	}
}

SharedPtr<uikit::ColorArea> uikit::makeColorArea() {
	auto area = make_sptr<ColorArea>();
	area->build();
	return area;
}

/**/

namespace {
	math::dvec2 unit(ref<const math::dvec2> position_) noexcept {
		// NaN goes to 0
		return math::dvec2 {
			position_.x > 0. ? std::min(position_.x, 1.) : 0.,
			position_.y > 0. ? std::min(position_.y, 1.) : 0.
		};
	}
}
