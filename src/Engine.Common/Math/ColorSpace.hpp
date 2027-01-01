#pragma once

#include "Vector.hpp"
#include "../Optional.hpp"
#include "../String.hpp"
#include "../Types.hpp"
#include "../Wrapper.hpp"
#include "../Collection/Array.hpp"

namespace hg::math {
	/* IEC 61966-2-1 */
	[[nodiscard]] extern f64 srgbToLinear(const f64 value_) noexcept;

	[[nodiscard]] extern f64 linearToSrgb(const f64 value_) noexcept;

	[[nodiscard]] extern dvec3 srgbToLinear(ref<const dvec3> value_) noexcept;

	[[nodiscard]] extern dvec3 linearToSrgb(ref<const dvec3> value_) noexcept;

	/* Both work on sRGB values: hue in degrees 0..360, the rest 0..1. */
	[[nodiscard]] extern dvec3 hsvToRgb(ref<const dvec3> hsv_) noexcept;

	[[nodiscard]] extern dvec3 rgbToHsv(ref<const dvec3> rgb_) noexcept;

	/* Six or three digits with an optional '#', outer spaces ignored. */
	[[nodiscard]] extern Opt<dvec3> parseHexColor(const StringView text_) noexcept;

	[[nodiscard]] extern String formatHexColor(ref<const dvec3> srgb_);

	/* The largest channel, NaN if any channel is. */
	[[nodiscard]] extern f64 strengthOf(ref<const dvec3> linear_) noexcept;

	[[nodiscard]] extern Opt<dvec3> tintOf(ref<const dvec3> linear_) noexcept;

	/* Clamped and rounded, NaN is 0. */
	[[nodiscard]] extern Array<u8, 3> colorBytes(ref<const dvec3> srgb_) noexcept;
}
