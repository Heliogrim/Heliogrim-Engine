#include "SliderMapping.hpp"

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
