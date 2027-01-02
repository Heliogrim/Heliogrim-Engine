#include "DirectionGlobe.hpp"

#include "DirectionDial.hpp"
#include "DirectionMapping.hpp"
#include "TextEditInternal.hpp"
#include "../../Atom/Text.hpp"
#include "../../Desc/Surface.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// Also the rounding of the reader
	constexpr auto unchangedDegrees = 1e-3;

	// Azimuth wrapped, elevation stopped at the poles
	[[nodiscard]] math::dvec2 bounded(ref<const math::dvec2> angles_);

	[[nodiscard]] bool isFinite(ref<const math::dvec2> angles_) noexcept;
}

/**/

uikit::DirectionGlobe::DirectionGlobe(sptr<DirectionDial> dial_) :
	InheritMeta(clone(dial_), ReflowClassList {}, nullptr),
	_dial(::hg::move(dial_)),
	_value(0., 0.),
	_drag(),
	_pressX(0.F),
	_side(1.F),
	_gestureStart(),
	_gestureMixed(false) {}

uikit::DirectionGlobe::~DirectionGlobe() {
	// The dial may outlive the globe, its surfaces must not point at it
	for (const auto& child : *_dial->children()) {
		if (const auto surface = Cast<Surface>(child.get()); surface != nullptr) {
			surface->stateHost = {};
		}
	}
}

string uikit::DirectionGlobe::getTag() const noexcept {
	return std::format(R"(DirectionGlobe <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::DirectionGlobe::isFocusable() const noexcept {
	return isPressable();
}

math::dvec2 uikit::DirectionGlobe::value() const noexcept {
	return _value;
}

void uikit::DirectionGlobe::setValue(const math::dvec2 next_) {

	if (next_ == _value) {
		return;
	}

	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	cancelDrag();
	show(next_);
}

void uikit::DirectionGlobe::follow(ref<const math::dvec2> next_) {
	if (not isDragging()) {
		show(next_);
	}
}

void uikit::DirectionGlobe::setMixed(const bool mixed_) {
	_mixed = mixed_;
	_dial->setMixed(mixed_);
}

bool uikit::DirectionGlobe::isDragging() const noexcept {
	return _drag.has_value() && _drag->isActive();
}

bool uikit::DirectionGlobe::isHeld() const noexcept {
	return _drag.has_value();
}

bool uikit::DirectionGlobe::isEditing() const noexcept {
	return isDragging();
}

void uikit::DirectionGlobe::cancelDrag() {
	endDrag(false);
}

math::dvec2 uikit::DirectionGlobe::gestureDelta() const noexcept {

	if (_gestureStart == None) {
		return math::dvec2 { 0., 0. };
	}

	return math::dvec2 { std::remainder(_value.x - _gestureStart->x, 360.), _value.y - _gestureStart->y };
}

sptr<uikit::DirectionDial> uikit::DirectionGlobe::dial() const noexcept {
	return _dial;
}

Widget::listen_handle_type uikit::DirectionGlobe::onInputChange(Widget::listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, ::hg::move(listenFn_));
}

void uikit::DirectionGlobe::disable() {
	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	cancelDrag();
	Input::disable();
}

void uikit::DirectionGlobe::setReadOnly(const bool readOnly_) {
	// As in disable()
	const auto self = shared_from_this();
	if (readOnly_) {
		cancelDrag();
	}
	Input::setReadOnly(readOnly_);
}

void uikit::DirectionGlobe::onBindingMissing(const StringView slot_, const bool missing_) {
	// As in disable()
	const auto self = shared_from_this();
	if (missing_ && slot_ == attr::InputData::value) {
		cancelDrag();
	}
	Input::onBindingMissing(slot_, missing_);
	_dial->setShown(not _missing);
}

void uikit::DirectionGlobe::settleEdit() {
	cancelDrag();
}

void uikit::DirectionGlobe::onStyleStatesChanged() {
	Input::onStyleStatesChanged();
	// The surfaces of the dial draw by the states of the globe
	_dial->onStyleStatesChanged();

	// Last, the handler may drop the widget
	if (styleStates() & InteractiveStateFlagBits::eDisable) {
		cancelDrag();
	}
}

EventReply uikit::DirectionGlobe::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left) {
		return EventResponse::eUnhandled;
	}

	// A press over a drag means its release was lost; the handler of the eCancel may drop or disable the globe
	const auto self = shared_from_this();
	cancelDrag();

	if (not isPressable() || root() == nullptr) {
		return EventResponse::eUnhandled;
	}

	constexpr auto endless = std::numeric_limits<f64>::infinity();
	_drag = Some(SliderGesture { { -endless, -90. }, { endless, 90. } });
	_pressX = static_cast<f32>(event_._pointer.x);
	_drag->press({ 0.F, -static_cast<f32>(event_._pointer.y) });

	return EventReply::consumed().withCapture().withFocus(self);
}

EventReply uikit::DirectionGlobe::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {

	if (event_._button != ::hg::engine::input::mouse::left || not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	endDrag(true);
	return EventReply::handled();
}

EventReply uikit::DirectionGlobe::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {

	if (not _drag.has_value()) {
		return EventResponse::eUnhandled;
	}

	if ((event_._button & ::hg::engine::input::mouse::left) == 0u) {
		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	// Until the first step, which starts from _value. 90 and 270 count as north, whatever cos() rounds them to
	if (not _drag->isActive()) {
		// A drag from such a value would never go live and still hold off follow()
		if (not isFinite(_value)) {
			return EventResponse::eConsumed;
		}

		_side = directionOf({ _value.x, 0. }).z < -1e-9 ? -1.F : 1.F;
	}

	// Px per degree on both axes
	const auto travel = _dial->radius() / 90.F;
	const auto target = _drag->move(
		{ _side * (static_cast<f32>(event_._pointer.x) - _pressX), -static_cast<f32>(event_._pointer.y) },
		_value,
		{ travel, travel },
		event_._modifier
	);

	if (target.has_value()) {
		const auto next = bounded(*target);
		if (isFinite(next) && next != _value) {
			_drag->markLive();
			// Last, the handler may drop the widget
			step(next, InputChangePhase::eLive);
		}
	}

	return EventResponse::eConsumed;
}

EventReply uikit::DirectionGlobe::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	// A press owns the keyboard, a step would cut into its gesture
	if (_drag.has_value()) {
		if (event_._key != input::key::escape) {
			return EventReply::consumed();
		}

		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	if (not isPressable()) {
		return EventResponse::eUnhandled;
	}

	const auto factor = scrubFactor(event_._modifier);
	auto next = _value;

	switch (event_._key) {
		// Right adds to the azimuth, so a dot in the south moves left
		case input::key::right: next.x += factor;
			break;
		case input::key::left: next.x -= factor;
			break;
		case input::key::up: next.y += factor;
			break;
		case input::key::down: next.y -= factor;
			break;
		case input::key::pageUp: next.y += 10.;
			break;
		case input::key::pageDown: next.y -= 10.;
			break;
		case input::key::home: next.y = -90.;
			break;
		case input::key::end: next.y = 90.;
			break;
		default: return EventResponse::eUnhandled;
	}

	next = bounded(next);
	if (isFinite(next) && next != bounded(_value)) {
		// The handler may drop the widget
		const auto self = shared_from_this();
		step(next, InputChangePhase::eCommit);
		_gestureStart = None;
	}
	return EventReply::consumed();
}

EventReply uikit::DirectionGlobe::invokeOnBlur(ref<const FocusEvent> event_) {
	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	cancelDrag();
	return Input::invokeOnBlur(event_);
}

void uikit::DirectionGlobe::build() {

	const auto self = shared_from_this();
	_dial->setParent(self);
	for (const auto& child : *_dial->children()) {
		if (const auto surface = Cast<Surface>(child.get()); surface != nullptr) {
			surface->stateHost = this;

		} else if (const auto text = Cast<Text>(child.get()); text != nullptr) {
			text->stateHost = self;
		}
	}
}

bool uikit::DirectionGlobe::isPressable() const noexcept {
	return isEditable() && not (styleStates() & InteractiveStateFlagBits::eDisable);
}

void uikit::DirectionGlobe::show(ref<const math::dvec2> value_) {
	_value = value_;
	_dial->setAngles(value_);
}

void uikit::DirectionGlobe::step(ref<const math::dvec2> next_, const InputChangePhase phase_) {

	if (_gestureStart == None) {
		_gestureStart = _value;
		_gestureMixed = _mixed;
	}

	setMixed(false);
	show(next_);
	emit(phase_);
}

void uikit::DirectionGlobe::endDrag(const bool commit_) {

	if (not _drag.has_value()) {
		return;
	}

	// Closed before the handler runs, which may start over or cancel
	const auto live = _drag->isLive();
	_drag = None;

	if (not live) {
		return;
	}

	// The handler may drop the widget
	const auto self = shared_from_this();
	const auto delta = gestureDelta();

	if (commit_ && (std::abs(delta.x) > unchangedDegrees || std::abs(delta.y) > unchangedDegrees)) {
		emit(InputChangePhase::eCommit);

	} else {
		setMixed(_gestureMixed);
		show(*_gestureStart);
		emit(InputChangePhase::eCancel);
	}

	_gestureStart = None;
}

void uikit::DirectionGlobe::emit(const InputChangePhase phase_) {
	// The event holds the widget while the listeners run
	::hg::discard = _emitter.emit(
		ReflowEventNames::InputChangeEvent,
		InputChangeEvent { shared_from_this(), phase_ }
	);
}

sptr<uikit::DirectionGlobe> uikit::makeDirectionGlobe() {
	auto globe = make_sptr<DirectionGlobe>(makeDirectionDial());
	globe->build();
	return globe;
}

/**/

namespace {
	math::dvec2 bounded(ref<const math::dvec2> angles_) {
		return math::dvec2 { hg::engine::reflow::uikit::wrappedAzimuth(angles_.x), std::clamp(angles_.y, -90., 90.) };
	}

	bool isFinite(ref<const math::dvec2> angles_) noexcept {
		return std::isfinite(angles_.x) && std::isfinite(angles_.y);
	}
}
