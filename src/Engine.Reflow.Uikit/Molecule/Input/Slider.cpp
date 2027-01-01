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

uikit::Slider::Slider(mref<SharedPtr<SliderTrack>> track_, const SliderScale scale_) :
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
	_scale(scale_),
	_span(),
	_gestureStart(),
	_gestureMixed(false) {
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

void uikit::Slider::setMixed(const bool mixed_) {
	_mixed = mixed_;
	_track->setMixed(0u, mixed_);
}

void uikit::Slider::setSpan(ref<const math::dvec2> span_) {
	_span = span_;
	if (not isDragging()) {
		showValue();
	}
}

math::dvec2 uikit::Slider::span() const noexcept {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	if (_span == None) {
		return limits;
	}

	return {
		math::clamp(_span.value().x, limits.min, limits.max),
		math::clamp(_span.value().y, limits.min, limits.max)
	};
}

uikit::Slider::value_type uikit::Slider::gestureDelta() const noexcept {
	return _gestureStart == None ? 0. : value() - _gestureStart.value();
}

bool uikit::Slider::isDragging() const noexcept {
	return _track->isDragging();
}

bool uikit::Slider::isChanged() const noexcept {

	if (_default == None || _missing) {
		return false;
	}

	// As InputFloat compares, so an eF32 value at its default is not changed
	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	return _mixed || narrowed(value(), precision) != narrowed(constrained(_default.value()), precision);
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
	const auto next = constrained(_default.value());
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

void uikit::Slider::setReadOnly(const bool readOnly_) {

	// As in disable(), the base writes to the widget after the track has locked
	const auto self = shared_from_this();
	if (readOnly_) {
		_track->cancelDrag();
	}
	Input<f64>::setReadOnly(readOnly_);
}

void uikit::Slider::onBindingMissing(const StringView slot_, const bool missing_) {

	// As in disable(), the base writes to the widget after the track has locked
	const auto self = shared_from_this();
	if (missing_ && slot_ == attr::InputData::value) {
		_track->cancelDrag();
	}
	Input<f64>::onBindingMissing(slot_, missing_);
}

void uikit::Slider::settleEdit() {
	_track->cancelDrag();
}

Widget::listen_handle_type uikit::Slider::onInputChange(listen_fn_type<InputChangeEvent> listenFn_) {
	return _emitter.on(ReflowEventNames::InputChangeEvent, hg::move(listenFn_));
}

uikit::Slider::value_type uikit::Slider::valueOf(const f64 position_) const noexcept {
	return valueAt(position_, span(), _scale);
}

uikit::Slider::value_type uikit::Slider::stepped(const f64 steps_) const noexcept {

	const auto step = getDataAttributes().valueOf<attr::InputData::step>();
	return steppedValue(value(), steps_, step, span(), _scale);
}

void uikit::Slider::moved(const f64 position_, const InputChangePhase phase_) {

	const auto drawn = span();

	// An empty range has nothing to drag and a value which is not finite nothing to return to
	if (_gestureStart == None && (drawn.x == drawn.y || not std::isfinite(value()))) {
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
		_gestureMixed = isMixed();
	}

	// The start comes back exactly, not as the value of its position
	const auto start = _gestureStart.value();
	const auto kept = phase_ == InputChangePhase::eCancel
		|| position_ == positionOf(start, drawn, _scale);
	const auto next = kept ? start : constrained(valueOf(position_));
	if (std::isfinite(next)) {
		send(next, phase_);
	}

	// The caller holds the widget
	if (phase_ != InputChangePhase::eLive) {
		_gestureStart = None;
	}
}

void uikit::Slider::commitKey(const value_type next_) {

	const auto drawn = span();
	const auto next = narrowed(next_, getDataAttributes().valueOf<attr::InputData::precision>());
	const auto sent = constrained(next_);

	// A value which is not finite has no delta, and a NaN would commit on every key
	// The clamped value as well, a value may already be the limit which the f32 rounds past
	if (drawn.x == drawn.y || not std::isfinite(value()) || not std::isfinite(next) ||
		next == value() || sent == value()) {
		return;
	}

	_gestureStart = value();
	_gestureMixed = isMixed();
	send(sent, InputChangePhase::eCommit);
	// The caller holds the widget
	_gestureStart = None;
}

uikit::Slider::value_type uikit::Slider::constrained(const value_type requested_) const noexcept {

	const auto& limits = getDataAttributes().valueOf<attr::InputData::limits>();
	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	return math::clamp(narrowed(requested_, precision), limits.min, limits.max);
}

void uikit::Slider::send(const value_type next_, const InputChangePhase phase_) {
	write(next_);
	setMixed(phase_ == InputChangePhase::eCancel && _gestureMixed);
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
	const auto drawn = span();
	const auto endless = isEndless(drawn.x) || isEndless(drawn.y);
	// Nothing to draw, so nothing to drag
	assertd(not endless);
	_track->setLocked(endless);
	_track->setPosition(0u, positionOf(value(), drawn, _scale));
}

/**/

SharedPtr<uikit::Slider> uikit::makeSlider(const SliderScale scale_) {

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
	auto result = make_sptr<Slider>(clone(track), scale_);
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
			const auto upper = isEndless(limits.max) ? std::max(slider->value(), slider->span().y) : limits.max;
			const auto lower = isEndless(limits.min) ? std::min(slider->value(), slider->span().x) : limits.min;
			slider->commitKey(upper_ ? upper : lower);
		}
	};

	return result;
}
