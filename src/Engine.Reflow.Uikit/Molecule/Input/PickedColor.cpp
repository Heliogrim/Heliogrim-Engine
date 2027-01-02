#include "PickedColor.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {

	[[nodiscard]] math::dvec3 clampedOf(ref<const math::dvec3> linear_) noexcept;

}

/**/

uikit::PickedColor::PickedColor(ref<const math::dvec3> linear_) {
	setLinear(linear_);
}

void uikit::PickedColor::setValue(const f64 value_) {
	if (_followsHsv) {
		setHsv(math::dvec3 { _hsv.x, _hsv.y, value_ });
		return;
	}

	_hsv.z = value_;
	_linear = _tint * math::srgbToLinear(value_);
}

void uikit::PickedColor::setHsv(ref<const math::dvec3> hsv_) {
	_followsHsv = true;
	_hsv = hsv_;
	_linear = math::srgbToLinear(math::hsvToRgb(hsv_));

	if (const auto tint = math::tintOf(_linear); tint.has_value()) {
		_tint = *tint;

	} else {
		const auto full = math::srgbToLinear(math::hsvToRgb(math::dvec3 { hsv_.x, hsv_.y, 1. }));
		_tint = math::tintOf(full).value_or(_tint);
	}
}

void uikit::PickedColor::setLinear(ref<const math::dvec3> linear_) {
	_linear = linear_;
	const auto clamped = clampedOf(linear_);
	const auto hsv = math::rgbToHsv(math::linearToSrgb(clamped));
	_hsv.z = hsv.z;

	const auto tint = math::tintOf(clamped);
	if (not tint.has_value()) {
		return;
	}

	_followsHsv = false;
	_tint = *tint;
	_hsv.y = hsv.y;
	if (hsv.y > 0.) {
		_hsv.x = hsv.x;
	}
}

void uikit::PickedColor::pickTint(ref<const math::dvec3> tint_) {
	const auto tint = math::tintOf(clampedOf(tint_));
	if (not tint.has_value()) {
		return;
	}

	const auto largest = math::strengthOf(_linear);
	const auto strength = std::isfinite(largest) && largest > 0. ? largest : 0.;
	// Black takes hue and saturation from this first call
	setLinear(*tint);
	setLinear(*tint * strength);
	_tint = *tint;
}

ref<const math::dvec3> uikit::PickedColor::linear() const noexcept {
	return _linear;
}

ref<const math::dvec3> uikit::PickedColor::tint() const noexcept {
	return _tint;
}

ref<const math::dvec3> uikit::PickedColor::hsv() const noexcept {
	return _hsv;
}

/**/

namespace {
	math::dvec3 clampedOf(ref<const math::dvec3> linear_) noexcept {
		// NaN stays, it is the first argument
		return math::dvec3 { std::max(linear_.x, 0.), std::max(linear_.y, 0.), std::max(linear_.z, 0.) };
	}
}
