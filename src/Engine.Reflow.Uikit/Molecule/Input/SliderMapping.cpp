#include "SliderMapping.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

f64 uikit::positionOf(const f64 value_, ref<const math::dvec2> span_, const SliderScale scale_) {
	assertd(scale_ != SliderScale::eLog || span_.x > 0.0);

	// Negated, so that NaN lands here; also keeps the logarithm off values it cannot take
	if (span_.x == span_.y || not (value_ > span_.x)) {
		return 0.0;
	}

	if (value_ >= span_.y) {
		return 1.0;
	}

	if (scale_ == SliderScale::eLog) {
		return std::log(value_ / span_.x) / std::log(span_.y / span_.x);
	}

	return (value_ - span_.x) / (span_.y - span_.x);
}

f64 uikit::valueAt(const f64 position_, ref<const math::dvec2> span_, const SliderScale scale_) {
	assertd(scale_ != SliderScale::eLog || span_.x > 0.0);

	if (not (position_ > 0.0)) {
		return span_.x;
	}

	if (position_ >= 1.0) {
		return span_.y;
	}

	if (scale_ == SliderScale::eLog) {
		// The product can round past the end
		return std::min(span_.x * std::pow(span_.y / span_.x, position_), span_.y);
	}

	return std::lerp(span_.x, span_.y, position_);
}

f64 uikit::steppedValue(
	const f64 value_,
	const f64 steps_,
	const f64 step_,
	ref<const math::dvec2> span_,
	const SliderScale scale_
) {

	if (std::isnan(value_) || (steps_ > 0.0 ? value_ >= span_.y : value_ <= span_.x)) {
		return value_;
	}

	// From the end of the span when the value comes from outside
	const auto from = steps_ > 0.0 ? std::max(value_, span_.x) : std::min(value_, span_.y);
	if (step_ <= 0.0 && scale_ == SliderScale::eLog) {
		return valueAt(positionOf(from, span_, scale_) + steps_ / 100.0, span_, scale_);
	}

	const auto size = step_ > 0.0 ? step_ : (span_.y - span_.x) / 100.0;
	return math::clamp(from + steps_ * size, span_.x, span_.y);
}

math::dvec2 uikit::spanWithin(ref<const math::dvec2> span_, ref<const math::dvec2> limits_) {
	return { math::clamp(span_.x, limits_.x, limits_.y), math::clamp(span_.y, limits_.x, limits_.y) };
}

f64 uikit::edgeValue(
	const f64 value_,
	ref<const math::dvec2> limits_,
	ref<const math::dvec2> span_,
	const bool upper_
) {

	if (upper_) {
		return isEndless(limits_.y) ? std::max(value_, span_.y) : limits_.y;
	}

	return isEndless(limits_.x) ? std::min(value_, span_.x) : limits_.x;
}

bool uikit::isEndless(const f64 limit_) {
	return std::abs(limit_) >= static_cast<f64>(std::numeric_limits<f32>::max());
}
