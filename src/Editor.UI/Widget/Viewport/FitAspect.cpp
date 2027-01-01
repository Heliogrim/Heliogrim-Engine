#include "FitAspect.hpp"

import Engine.Common;
import std;

using namespace hg;

math::uivec2 hg::engine::reflow::fitAspect(const math::uivec2 box_, const float aspectRatio_) noexcept {
	const auto width = static_cast<float>(box_.x);
	const auto height = static_cast<float>(box_.y);

	if (not std::isfinite(aspectRatio_) || aspectRatio_ <= 0.F) {
		return box_;
	}

	const auto fitted = math::compMin<float>({ width, height }, { height * aspectRatio_, width / aspectRatio_ });
	return math::compMax<u32>(
		{ static_cast<u32>(std::lround(fitted.x)), static_cast<u32>(std::lround(fitted.y)) },
		math::uivec2 { 1u }
	);
}
