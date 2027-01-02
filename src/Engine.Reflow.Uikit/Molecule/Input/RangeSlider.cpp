#include "RangeSlider.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

#include "SliderMapping.hpp"

import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// The ends as they are drawn: both at the low one when the high one is below it
	[[nodiscard]] math::dvec2 ordered(ref<const math::dvec2> value_) noexcept;
}

uikit::RangeSlider::RangeSlider(mref<SharedPtr<SliderTrack>> track_, const SliderScale scale_) :
	InheritMeta(
		hg::move(track_),
		scale_,
		RangeSliderDataAttributes {
			math::dvec2 { 0., 1. },
			InputFloatPrecision::eF64,
			0.,
			math::dvec2 { 0., 0. }
		}
	),
	_mixedEnds() {}

uikit::RangeSlider::~RangeSlider() = default;

string uikit::RangeSlider::getTag() const noexcept {
	return std::format(R"(RangeSlider <{:#x}>)", reinterpret_cast<u64>(this));
}

void uikit::RangeSlider::setMixed(const u32 handle_, const bool mixed_) {
	_mixedEnds[handle_] = mixed_;
	_mixed = _mixedEnds[0u] || _mixedEnds[1u];
	_track->setMixed(handle_, mixed_);
}

uikit::RangeSlider::value_type uikit::RangeSlider::gestureDelta() const noexcept {

	if (_gestureStart == None) {
		return { 0., 0. };
	}

	// An end which is not finite has not moved
	const auto delta = value() - _gestureStart.value();
	return { std::isfinite(delta.x) ? delta.x : 0., std::isfinite(delta.y) ? delta.y : 0. };
}

bool uikit::RangeSlider::isChanged() const noexcept {

	if (_default == None || _missing) {
		return false;
	}

	if (_mixed) {
		return true;
	}

	const auto precision = getDataAttributes().valueOf<attr::InputData::precision>();
	const auto current = value();
	const auto equals = [&current, precision](ref<const math::dvec2> other_) {
		return narrowed(current.x, precision) == narrowed(other_.x, precision) &&
			narrowed(current.y, precision) == narrowed(other_.y, precision);
	};

	// The value is not ordered first, else a reversed one at an equal default could not be reset
	const auto fallback = math::dvec2 { constrained(_default.value().x), constrained(_default.value().y) };
	return not equals(fallback) && not equals(ordered(fallback));
}

void uikit::RangeSlider::reset() {

	const auto self = beginReset();
	if (self == nullptr) {
		return;
	}

	const auto next = ordered({ constrained(_default.value().x), constrained(_default.value().y) });
	setMixed(0u, false);
	setMixed(1u, false);
	send(next, InputChangePhase::eCommit);
}

f64 uikit::RangeSlider::stepped(const u32 handle_, const f64 steps_) const noexcept {

	const auto step = getDataAttributes().valueOf<attr::InputData::step>();
	return steppedValue(ordered(value())[handle_], steps_, step, span(), _scale);
}

void uikit::RangeSlider::moved(const u32 handle_, const f64 position_, const InputChangePhase phase_) {

	const auto drawn = span();
	// Neither an empty span nor a value which is not finite gives a position to move from
	if (_gestureStart == None && (drawn.x == drawn.y || not std::isfinite(value()[handle_]))) {
		showValue();
		return;
	}

	if (not openGesture(phase_, _mixedEnds[handle_])) {
		return;
	}

	const auto start = _gestureStart.value();
	auto next = ordered(start);

	// A pointer at the start position keeps both ends, which may be off the limits or the precision
	const auto kept = phase_ == InputChangePhase::eCancel || position_ == positionOf(next[handle_], drawn, _scale);
	if (kept) {
		next = start;

	} else {
		next[handle_] = constrained(valueOf(position_), handle_, next);
	}

	if (std::isfinite(next[handle_])) {
		setMixed(handle_, phase_ == InputChangePhase::eCancel && _gestureMixed);
		send(next, phase_);
	}

	if (phase_ != InputChangePhase::eLive) {
		_gestureStart = None;
	}
}

void uikit::RangeSlider::commitKey(const u32 handle_, const f64 next_) {

	const auto drawn = span();
	const auto current = value();
	auto result = ordered(current);
	// An end which is off the limits or the precision stays until the value moves
	const auto next = narrowed(next_, getDataAttributes().valueOf<attr::InputData::precision>());
	const auto sent = constrained(next_, handle_, result);
	if (drawn.x == drawn.y || not std::isfinite(current[handle_]) || not std::isfinite(next) ||
		next == result[handle_] || sent == result[handle_]) {
		return;
	}

	result[handle_] = sent;
	_gestureStart = current;
	setMixed(handle_, false);
	send(result, InputChangePhase::eCommit);
	_gestureStart = None;
}

f64 uikit::RangeSlider::constrained(
	const f64 requested_,
	const u32 handle_,
	ref<const value_type> base_
) const noexcept {

	const auto limited = constrained(requested_);
	if (not std::isfinite(base_[1u - handle_])) {
		return limited;
	}

	return handle_ == 0u ? std::min(limited, base_.y) : std::max(limited, base_.x);
}

void uikit::RangeSlider::write(const value_type next_) {
	::hg::discard = getDataAttributes().update<attr::InputData::value>(next_);
	// Under a drag the track holds the positions
	if (isDragging()) {
		showRange();

	} else {
		showValue();
	}
}

void uikit::RangeSlider::showValue() {
	const auto drawn = span();
	lockEndless(drawn);

	const auto shown = ordered(value());
	_track->setPosition(0u, positionOf(shown.x, drawn, _scale));
	_track->setPosition(1u, positionOf(shown.y, drawn, _scale));
	showRange();
}

void uikit::RangeSlider::showRange() {
	const auto low = _track->position(0u);
	const auto high = _track->position(1u);
	// Each bound is the other handle and holds its own one; an end which is not finite bounds nothing
	const auto current = value();
	_track->setBounds(0u, 0., std::isfinite(current.y) ? std::max(low, high) : 1.);
	_track->setBounds(1u, std::isfinite(current.x) ? std::min(low, high) : 0., 1.);
	_track->setFill(0u, low, high);
}

/**/

SharedPtr<uikit::RangeSlider> uikit::makeRangeSlider(const SliderScale scale_) {

	// Filled between the handles
	auto track = makeInputSliderTrack(2u);
	auto result = make_sptr<RangeSlider>(clone(track), scale_);
	track->setParent(result);

	track->onMove = RangeSlider::weakly(
		result,
		[](RangeSlider& slider_, const u32 handle_, const f64 position_, const InputChangePhase phase_) {
			slider_.moved(handle_, position_, phase_);
		}
	);
	track->onStep = RangeSlider::weakly(result, [](RangeSlider& slider_, const u32 handle_, const f64 steps_) {
		slider_.commitKey(handle_, slider_.stepped(handle_, steps_));
	});
	track->onEdge = RangeSlider::weakly(result, [](RangeSlider& slider_, const u32 handle_, const bool upper_) {
		const auto& limits = slider_.getDataAttributes().valueOf<attr::InputData::limits>();
		const auto current = ordered(slider_.value())[handle_];
		slider_.commitKey(handle_, edgeValue(current, limits, slider_.span(), upper_));
	});

	return result;
}

/**/

namespace {
	math::dvec2 ordered(ref<const math::dvec2> value_) noexcept {
		const auto reversed = value_.x > value_.y && std::isfinite(value_.x) && std::isfinite(value_.y);
		return { value_.x, reversed ? value_.x : value_.y };
	}
}
