#pragma once

#include "SliderScale.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

// A span is { lower, upper }; eLog needs a lower end above zero
namespace hg::engine::reflow::uikit {
	/** 0..1; 0 for NaN and for an empty span. */
	[[nodiscard]] extern f64 positionOf(const f64 value_, ref<const math::dvec2> span_, const SliderScale scale_);

	/** The position is clamped to 0..1, NaN is the lower end; the ends are returned exactly. */
	[[nodiscard]] extern f64 valueAt(const f64 position_, ref<const math::dvec2> span_, const SliderScale scale_);
}
