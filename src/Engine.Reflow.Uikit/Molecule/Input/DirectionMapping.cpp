#include "DirectionMapping.hpp"

#include <Engine.Common/Math/MathDefaultDefine.hpp>

import Engine.Common;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto radiansPerDegree = std::numbers::pi / 180.0;
}

math::dvec3 uikit::directionOf(ref<const math::dvec2> angles_) {

	const auto azimuth = angles_.x * radiansPerDegree;
	const auto elevation = angles_.y * radiansPerDegree;
	const auto level = std::cos(elevation);

	return { level * std::sin(azimuth), std::sin(elevation), level * std::cos(azimuth) };
}

math::dvec2 uikit::anglesOf(ref<const math::dvec3> direction_) {

	// Rounding can leave a unit vector just above 1
	const auto up = math::clamp(direction_.y, -1.0, 1.0);
	const auto azimuth = std::abs(up) == 1.0 ?
		0.0 :
		wrappedAzimuth(std::atan2(direction_.x, direction_.z) / radiansPerDegree);

	// The zero drops a negative one
	return { azimuth, std::asin(up) / radiansPerDegree + 0.0 };
}

f64 uikit::wrappedAzimuth(const f64 degrees_) {

	auto wrapped = std::fmod(degrees_, 360.0);
	if (wrapped < 0.0) {
		wrapped += 360.0;
	}

	// A tiny negative angle rounds up to 360; the zero also drops a negative one
	return wrapped == 0.0 || wrapped >= 360.0 ? 0.0 : wrapped;
}

bool uikit::sameDirection(ref<const math::dvec2> left_, ref<const math::dvec2> right_) {

	const auto left = directionOf(left_);
	const auto right = directionOf(right_);

	return std::abs(left.x - right.x) <= 1e-6 &&
		std::abs(left.y - right.y) <= 1e-6 &&
		std::abs(left.z - right.z) <= 1e-6;
}

uikit::DirectionPoint uikit::directionPointOf(ref<const math::dvec2> angles_) {

	const auto direction = directionOf(angles_);
	// East and the zenith come out a hair north of zero
	return { .offset = { direction.x, direction.y }, .front = direction.z <= 1e-9 };
}
