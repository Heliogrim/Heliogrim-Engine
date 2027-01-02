#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>

import Engine.Common;
import Engine.Graphics;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		// The colour of the bar at each of its stops, which are evenly spaced over a width of 10 px per step
		[[nodiscard]] Vector<math::uivec3> stopColors(ref<const sptr<uikit::SliderTrack>> track_, const u32 stops_);
	}

	TEST(ColorBar, KelvinIsEvenInMired) {
		EXPECT_NEAR(kelvinPosition(5600.), 0.81570, 1e-5);
		EXPECT_NEAR(kelvinAt(0.5), 3193.28, 0.01);

		EXPECT_EQ(kelvinAt(0.), 1900.);
		EXPECT_EQ(kelvinAt(1.), 10000.);
		EXPECT_EQ(kelvinPosition(1900.), 0.);
		EXPECT_EQ(kelvinPosition(10000.), 1.);

		/* Each is the inverse of the other. */

		for (auto kelvin = 1900.; kelvin <= 10000.; kelvin += 100.) {
			EXPECT_NEAR(kelvinAt(kelvinPosition(kelvin)), kelvin, 1e-6);
		}

		/* Outside and not a number. */

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto infinity = std::numeric_limits<f64>::infinity();
		EXPECT_EQ(kelvinAt(-1.), 1900.);
		EXPECT_EQ(kelvinAt(2.), 10000.);
		EXPECT_EQ(kelvinAt(nan), 1900.);
		EXPECT_EQ(kelvinPosition(100.), 0.);
		EXPECT_EQ(kelvinPosition(20000.), 1.);
		EXPECT_EQ(kelvinPosition(nan), 0.);
		EXPECT_EQ(kelvinPosition(infinity), 1.);
		EXPECT_EQ(kelvinAt(infinity), 10000.);
		EXPECT_EQ(kelvinAt(-infinity), 1900.);
		EXPECT_EQ(kelvinPosition(-infinity), 0.);

		/* The bar shows these temperatures: 33 stops. */

		const auto colors = stopColors(makeKelvinBar(), 33u);
		ASSERT_EQ(colors.size(), 33uz);

		const auto expected = [](const f64 kelvin_) {
			const auto bytes = math::colorBytes(math::linearToSrgb(math::kelvinToLinear(kelvin_)));
			return math::uivec3 { bytes[0], bytes[1], bytes[2] };
		};
		for (auto i = 0uz; i < colors.size(); ++i) {
			const auto kelvin = 1. / (1. / 1900. - static_cast<f64>(i) / 32. * (1. / 1900. - 1. / 10000.));
			EXPECT_EQ(colors[i], expected(kelvin)) << i;
		}
	}

	TEST(ColorBar, HueCorners) {
		const auto track = makeHueBar();
		const auto colors = stopColors(track, 7u);
		ASSERT_EQ(colors.size(), 7uz);

		constexpr auto expected = std::to_array<math::uivec3>({
			{ 255u, 0u, 0u },
			{ 255u, 255u, 0u },
			{ 0u, 255u, 0u },
			{ 0u, 255u, 255u },
			{ 0u, 0u, 255u },
			{ 255u, 0u, 255u },
			{ 255u, 0u, 0u }
		});
		for (auto i = 0uz; i < colors.size(); ++i) {
			EXPECT_EQ(colors[i], expected[i]) << i;
		}

		/* The names the theme styles. */

		EXPECT_TRUE(track->getStaticClassList().contains(UikitComponentNames::colorBarTrack));
		const auto paint = Cast<uikit::GradientPaint>((*track->children())[0]);
		ASSERT_NE(paint, nullptr);
		EXPECT_EQ(paint->component, UikitComponentNames::colorBar);

		const auto handle = track->handle(0u);
		EXPECT_EQ(handle->component, UikitComponentNames::colorBarHandle);
		track->setMixed(0u, true);
		EXPECT_EQ(handle->component, UikitComponentNames::colorBarHandle);
	}

	TEST(ColorBar, OwnBarStaysForSliders) {
		const auto track = makeInputSliderTrack(1u);
		const auto bar = (*track->children())[0];

		EXPECT_EQ(Cast<uikit::GradientPaint>(bar), nullptr);
		const auto surface = Cast<uikit::Surface>(bar);
		ASSERT_NE(surface, nullptr);
		EXPECT_EQ(surface->component, UikitComponentNames::sliderBar);
	}

	/**/

	namespace {
		Vector<math::uivec3> stopColors(ref<const sptr<uikit::SliderTrack>> track_, const u32 stops_) {
			auto colors = Vector<math::uivec3> {};
			const auto paint = Cast<uikit::GradientPaint>((*track_->children())[0]);
			if (paint == nullptr) {
				return colors;
			}

			paint->getLayoutState().layoutOffset = math::vec2 { 0.F, 0.F };
			paint->getLayoutState().layoutSize = math::vec2 { 10.F * static_cast<f32>(stops_ - 1u), 12.F };
			// Only a style gives the alpha, and no theme is set here
			paint->getStyleAttributes().update<attr::PaintStyle::tint>(engine::color { 255.F, 255.F, 255.F, 255.F });

			auto buffer = ReflowCommandBuffer {};
			paint->render(&buffer);

			for (u32 i = 0u; i < stops_; ++i) {
				for (const auto& vertex : buffer._opaque.vertices) {
					if (std::abs(vertex.position.x - 10.F * static_cast<f32>(i)) < 1e-3F) {
						colors.emplace_back(math::uivec3 { vertex.color.x, vertex.color.y, vertex.color.z });
						break;
					}
				}
			}
			return colors;
		}
	}
}
