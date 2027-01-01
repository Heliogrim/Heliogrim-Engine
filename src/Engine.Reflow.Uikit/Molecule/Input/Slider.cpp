#include "Slider.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "SliderMapping.hpp"
#include "../../UikitComponentNames.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

uikit::Slider::Slider(mref<SharedPtr<SliderTrack>> track_) :
	InheritMeta(clone(track_), ReflowClassList {}, nullptr),
	Atom(
		{
			InputFloatDataAttributes {
				math::dvec2 { 0., 1. },
				InputFloatPrecision::eF64,
				0.,
				0.
			}
		},
		{},
		{}
	),
	_track(hg::move(track_)),
	_gestureStart() {
	bindAttributeOwner(this);
}

uikit::Slider::~Slider() = default;

string uikit::Slider::getTag() const noexcept {
	return std::format(R"(Slider <{:#x}>)", reinterpret_cast<u64>(this));
}

bool uikit::Slider::shouldTick() const noexcept {
	return state().isLayoutOrRenderPending();
}

void uikit::Slider::tick() {
	// A bound value or new limits, also during a drag which has sent nothing
	if (_gestureStart == None) {
		showValue();
	}
}

void uikit::Slider::onStyleStatesChanged() {
	Input<f64>::onStyleStatesChanged();

	// The track greys its handles and cancels its drag; last, that handler may drop the widget.
	// disable() ends the drag before, InputBase writes to the widget after this
	const auto disabled = static_cast<bool>(styleStates() & InteractiveStateFlagBits::eDisable);
	_track->setStyleState(InteractiveStateFlagBits::eDisable, disabled);
}

SharedPtr<uikit::SliderTrack> uikit::Slider::track() const noexcept {
	return _track;
}

uikit::Slider::value_type uikit::Slider::value() const noexcept {
	return getDataAttributes().valueOf<attr::InputData::value>();
}

void uikit::Slider::setValue(const value_type next_) {

	if (next_ == value()) {
		return;
	}

	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	_track->cancelDrag();
	write(next_);
}

uikit::Slider::value_type uikit::Slider::gestureDelta() const noexcept {
	return _gestureStart == None ? 0. : value() - _gestureStart.value();
}

bool uikit::Slider::isDragging() const noexcept {
	return _track->isDragging();
}

bool uikit::Slider::isEditing() const noexcept {
	return isDragging();
}

void uikit::Slider::reset() {

	if (_default == None || _missing) {
		return;
	}

	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	const auto next = math::clamp(_default.value(), limits.min, limits.max);
	// A drag ends without its own cancel, the commit below stands
	_gestureStart = None;
	_track->cancelDrag();
	send(next, InputChangePhase::eCommit);
}

void uikit::Slider::disable() {

	// The handler of the eCancel may drop the widget
	const auto self = shared_from_this();
	_track->cancelDrag();
	Input<f64>::disable();
}

void uikit::Slider::settleEdit() {
	_track->cancelDrag();
}

Widget::listen_handle_type uikit::Slider::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

uikit::Slider::value_type uikit::Slider::valueOf(const f64 position_) const noexcept {
	return valueAt(position_, getDataAttributes().valueOf<attr::InputData::limits>(), SliderScale::eLinear);
}

uikit::Slider::value_type uikit::Slider::stepped(const f64 steps_) const noexcept {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	const auto step = getDataAttributes().valueOf<attr::InputData::step>();
	const auto size = step > 0. ? step : (limits.max - limits.min) / 100.;
	return math::clamp(value() + steps_ * size, limits.min, limits.max);
}

void uikit::Slider::moved(const f64 position_, const InputChangePhase phase_) {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();

	// An empty range has nothing to drag, the handle stays
	if (_gestureStart == None && limits.min == limits.max) {
		showValue();
		return;
	}

	// The track cancels only a drag that sent a step, so here reset() has ended it
	if (phase_ == InputChangePhase::eCancel && _gestureStart == None) {
		return;
	}

	// Nothing is written before the first step of a gesture
	if (_gestureStart == None) {
		_gestureStart = value();
	}

	// The start comes back exactly, not as the value of its position
	const auto start = _gestureStart.value();
	const auto kept = phase_ == InputChangePhase::eCancel
		|| position_ == positionOf(start, limits, SliderScale::eLinear);
	send(kept ? start : valueOf(position_), phase_);

	// The caller holds the widget
	if (phase_ != InputChangePhase::eLive) {
		_gestureStart = None;
	}
}

void uikit::Slider::commitKey(const value_type next_) {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();

	// A NaN never equals itself and would commit on every key
	if (limits.min == limits.max || not std::isfinite(next_) || next_ == value()) {
		return;
	}

	_gestureStart = value();
	send(next_, InputChangePhase::eCommit);
	// The caller holds the widget
	_gestureStart = None;
}

void uikit::Slider::send(const value_type next_, const InputChangePhase phase_) {
	write(next_);
	// Last, a listener reads the settled slider
	::hg::discard = _emitter.emit(ReflowEventNames::InputChangeEvent, InputChangeEvent { shared_from_this(), phase_ });
}

void uikit::Slider::write(const value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
	if (not isDragging()) {
		showValue();
	}
}

void uikit::Slider::showValue() {
	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	_track->setPosition(0u, positionOf(value(), limits, SliderScale::eLinear));
}

/**/

SharedPtr<uikit::Slider> uikit::makeSlider() {

	auto track = makeSliderTrack(
		{
			.track = UikitComponentNames::sliderTrack,
			.bar = UikitComponentNames::sliderBar,
			.fills = { UikitComponentNames::sliderFill },
			.handle = UikitComponentNames::sliderHandle,
			.handleMixed = UikitComponentNames::sliderHandleMixed
		},
		1u
	);
	// Filled from the lower limit to the handle
	auto result = make_sptr<Slider>(clone(track));
	track->setParent(result);

	// Held during the call, a listener may drop the slider
	const auto weak = wptr<Slider> { result };
	track->onMove = [weak](const u32, const f64 position_, const InputChangePhase phase_) {
		if (const auto slider = weak.lock(); slider != nullptr) {
			slider->moved(position_, phase_);
		}
	};
	track->onStep = [weak](const u32, const f64 steps_) {
		if (const auto slider = weak.lock(); slider != nullptr) {
			slider->commitKey(slider->stepped(steps_));
		}
	};
	track->onEdge = [weak](const u32, const bool upper_) {
		if (const auto slider = weak.lock(); slider != nullptr) {
			const auto& limits = slider->getDataAttributes().valueOf<attr::InputData::limits>();
			slider->commitKey(upper_ ? limits.max : limits.min);
		}
	};

	return result;
}
