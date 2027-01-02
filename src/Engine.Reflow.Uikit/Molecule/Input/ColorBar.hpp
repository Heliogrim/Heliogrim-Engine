#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	class SliderTrack;

	/** A bar over the hues, the position is the hue / 360. */
	[[nodiscard]] extern SharedPtr<SliderTrack> makeHueBar();

	/** A bar over the colour temperatures, even in mired. */
	[[nodiscard]] extern SharedPtr<SliderTrack> makeKelvinBar();

	// Outside of the range the nearer end, NaN the lower one
	[[nodiscard]] extern f64 kelvinPosition(const f64 kelvin_) noexcept;

	[[nodiscard]] extern f64 kelvinAt(const f64 position_) noexcept;
}
