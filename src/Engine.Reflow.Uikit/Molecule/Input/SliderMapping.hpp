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

	/**
	 * Moves by `steps_` and stops at the ends of the span; a step away from a value outside it returns that value.
	 * A NaN stays.
	 * A set step is in values; one of zero or less is a hundredth of the span, on eLog of the track.
	 */
	[[nodiscard]] extern f64 steppedValue(
		const f64 value_,
		const f64 steps_,
		const f64 step_,
		ref<const math::dvec2> span_,
		const SliderScale scale_
	);

	/** span_ with both ends clamped into limits_. */
	[[nodiscard]] extern math::dvec2 spanWithin(ref<const math::dvec2> span_, ref<const math::dvec2> limits_);

	/** Where Home or End takes value_: the limit, at an endless one the end of the span unless value_ is beyond it. */
	[[nodiscard]] extern f64 edgeValue(
		const f64 value_,
		ref<const math::dvec2> limits_,
		ref<const math::dvec2> span_,
		const bool upper_
	);

	/** A limit no track can draw, at least the largest f32. */
	[[nodiscard]] extern bool isEndless(const f64 limit_);
}
