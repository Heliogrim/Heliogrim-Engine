#include "Slider.hpp"

#include "SliderMapping.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

uikit::Slider::Slider(mref<SharedPtr<SliderTrack>> track_, const SliderScale scale_) :
	InheritMeta(
		hg::move(track_),
		scale_,
		InputFloatDataAttributes {
			math::dvec2 { 0., 1. },
			InputFloatPrecision::eF64,
			0.,
			0.
		}
	) {}

uikit::Slider::~Slider() = default;

string uikit::Slider::getTag() const noexcept {
	return std::format(R"(Slider <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::Slider::setMixed(const bool mixed_) {
	_mixed = mixed_;
	_track->setMixed(0u, mixed_);
}

uikit::Slider::value_type uikit::Slider::gestureDelta() const noexcept {
	return _gestureStart == None ? 0. : value() - _gestureStart.value();
}

bool uikit::Slider::isChanged() const noexcept {

	if (_default == None || _missing) {
		return false;
	}

	// As InputFloat compares, so an eF32 value at its default is not changed
	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	return _mixed || narrowed(value(), precision) != narrowed(constrained(_default.value()), precision);
}

void uikit::Slider::reset() {

	const auto self = beginReset();
	if (self == nullptr) {
		return;
	}

	const auto next = constrained(_default.value());
	setMixed(false);
	send(next, InputChangePhase::eCommit);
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

	if (not openGesture(phase_, isMixed())) {
		return;
	}

	// The start comes back exactly, not as the value of its position
	const auto start = _gestureStart.value();
	const auto kept = phase_ == InputChangePhase::eCancel
		|| position_ == positionOf(start, drawn, _scale);
	const auto next = kept ? start : constrained(valueOf(position_));
	if (std::isfinite(next)) {
		setMixed(phase_ == InputChangePhase::eCancel && _gestureMixed);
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
	setMixed(false);
	send(sent, InputChangePhase::eCommit);
	// The caller holds the widget
	_gestureStart = None;
}

void uikit::Slider::write(const value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
	if (not isDragging()) {
		showValue();
	}
}

void uikit::Slider::showValue() {
	const auto drawn = span();
	lockEndless(drawn);
	_track->setPosition(0u, positionOf(value(), drawn, _scale));
}

/**/

SharedPtr<uikit::Slider> uikit::makeSlider(const SliderScale scale_) {

	// Filled from the lower limit to the handle
	auto track = makeInputSliderTrack(1u);
	auto result = make_sptr<Slider>(clone(track), scale_);
	track->setParent(result);

	track->onMove = Slider::weakly(
		result,
		[](Slider& slider_, const u32, const f64 position_, const InputChangePhase phase_) {
			slider_.moved(position_, phase_);
		}
	);
	track->onStep = Slider::weakly(result, [](Slider& slider_, const u32, const f64 steps_) {
		slider_.commitKey(slider_.stepped(steps_));
	});
	track->onEdge = Slider::weakly(result, [](Slider& slider_, const u32, const bool upper_) {
		const auto& limits = slider_.getDataAttributes().valueOf<attr::InputData::limits>();
		slider_.commitKey(edgeValue(slider_.value(), limits, slider_.span(), upper_));
	});

	return result;
}
