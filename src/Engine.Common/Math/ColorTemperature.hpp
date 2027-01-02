#pragma once

#include "Vector.hpp"
#include "../Optional.hpp"
#include "../Types.hpp"
#include "../Wrapper.hpp"

namespace hg::math {
	inline constexpr f64 minKelvin = 1900., maxKelvin = 10000.;

	/*
	 * CIE 1960, M. Krystek, "An algorithm to calculate correlated colour temperature", 1985,
	 * doi 10.1002/col.5080100109
	 */
	[[nodiscard]] extern dvec2 kelvinToUv(const f64 kelvin_) noexcept;

	/* Largest channel 1 */
	[[nodiscard]] extern dvec3 kelvinToLinear(const f64 kelvin_) noexcept;

	/* The temperature of the nearest colour, however far that is. None for black. */
	[[nodiscard]] extern Opt<f64> kelvinOf(ref<const dvec3> linear_);

	/* Rounded to 10 K, none unless the colour is near the curve. */
	[[nodiscard]] extern Opt<f64> shownKelvin(ref<const dvec3> linear_);
}
