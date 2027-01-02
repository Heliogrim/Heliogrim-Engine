#include "ColorBar.hpp"

#include "OpaqueColor.hpp"
#include "SliderTrack.hpp"
#include "../../UikitComponentNames.hpp"
#include "../../Atom/GradientPaint.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	constexpr auto coldestMired = 1e6 / math::maxKelvin;
	constexpr auto warmestMired = 1e6 / math::minKelvin;

	[[nodiscard]] SharedPtr<uikit::SliderTrack> makeColorBar(Vector<engine::color> stops_);
}

SharedPtr<uikit::SliderTrack> uikit::makeHueBar() {

	auto stops = Vector<engine::color> {};
	for (u32 i = 0u; i <= 6u; ++i) {
		stops.emplace_back(uikit::opaqueColor(math::hsvToRgb(math::dvec3 { 60. * i, 1., 1. })));
	}
	return makeColorBar(::hg::move(stops));
}

SharedPtr<uikit::SliderTrack> uikit::makeKelvinBar() {

	auto stops = Vector<engine::color> {};
	for (u32 i = 0u; i <= 32u; ++i) {
		stops.emplace_back(uikit::opaqueColor(math::linearToSrgb(math::kelvinToLinear(kelvinAt(i / 32.)))));
	}
	return makeColorBar(::hg::move(stops));
}

f64 uikit::kelvinPosition(const f64 kelvin_) noexcept {

	if (not (kelvin_ > math::minKelvin)) {
		return 0.;
	}

	if (kelvin_ >= math::maxKelvin) {
		return 1.;
	}

	return (warmestMired - 1e6 / kelvin_) / (warmestMired - coldestMired);
}

f64 uikit::kelvinAt(const f64 position_) noexcept {

	if (not (position_ > 0.)) {
		return math::minKelvin;
	}

	if (position_ >= 1.) {
		return math::maxKelvin;
	}

	return 1e6 / (warmestMired - position_ * (warmestMired - coldestMired));
}

/**/

namespace {
	SharedPtr<uikit::SliderTrack> makeColorBar(Vector<engine::color> stops_) {

		// shortcut: the gradient fills the bar, the handle's centre stops half a handle before its ends, so the picture
		// is off by up to 4 px there; the value is right. Inset the gradient if that shows.
		auto paint = uikit::makeGradientPaint(uikit::UikitComponentNames::colorBar, ReflowAxis::eXAxis);
		paint->setStops(::hg::move(stops_));

		// A bar is never mixed
		return uikit::makeSliderTrack(
			{
				.track = uikit::UikitComponentNames::colorBarTrack,
				.bar = uikit::UikitComponentNames::colorBar,
				.fills = {},
				.handle = uikit::UikitComponentNames::colorBarHandle,
				.handleMixed = uikit::UikitComponentNames::colorBarHandle
			},
			1u,
			::hg::move(paint)
		);
	}
}
