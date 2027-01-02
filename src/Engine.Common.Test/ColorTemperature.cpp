#include "pch.h"

/**/

import Engine.Common;

using namespace hg::math;
using namespace hg;

namespace hg::test {
	static String hexOf(const f64 kelvin_) {
		return formatHexColor(linearToSrgb(kelvinToLinear(kelvin_)));
	}

	static dvec3 linearOf(const StringView hex_) {
		return srgbToLinear(parseHexColor(hex_).value());
	}

	TEST(ColorTemperature, ReferencePoints) {
		struct Point {
			f64 kelvin;
			f64 u;
			f64 v;
		};

		constexpr Point points[] {
			{ 1900., 0.313620, 0.359683 },
			{ 2700., 0.262422, 0.351674 },
			{ 4000., 0.225150, 0.334340 },
			{ 5600., 0.206173, 0.317370 },
			{ 6500., 0.200495, 0.310324 },
			{ 10000., 0.190250, 0.293371 }
		};

		constexpr auto tolerance = 1e-6;
		for (const auto& [kelvin, u, v] : points) {
			const auto uv = kelvinToUv(kelvin);
			EXPECT_NEAR(uv.x, u, tolerance) << kelvin;
			EXPECT_NEAR(uv.y, v, tolerance) << kelvin;
		}
	}

	TEST(ColorTemperature, PlanckIsNear) {
		struct Point {
			f64 kelvin;
			f64 u;
			f64 v;
		};

		// Integrated from Planck (c2 1.4388e-2) and the CIE 1931 2 degree observer in 1 nm steps
		constexpr Point planck[] {
			{ 1900., 0.313627, 0.359711 },
			{ 2530., 0.270622, 0.353704 },
			{ 5030., 0.211118, 0.322814 },
			{ 10000., 0.190319, 0.293265 }
		};

		// The largest differences are 8.1e-5 and 1.07e-4
		constexpr auto tolerance = 1.2e-4;
		for (const auto& [kelvin, u, v] : planck) {
			const auto uv = kelvinToUv(kelvin);
			EXPECT_NEAR(uv.x, u, tolerance) << kelvin;
			EXPECT_NEAR(uv.y, v, tolerance) << kelvin;
		}
	}

	TEST(ColorTemperature, KnownColours) {
		EXPECT_EQ(hexOf(1900.), "#FF8401");
		EXPECT_EQ(hexOf(2700.), "#FFAD58");
		EXPECT_EQ(hexOf(4000.), "#FFD3A5");
		EXPECT_EQ(hexOf(5600.), "#FFEEE4");
		EXPECT_EQ(hexOf(6500.), "#FFF8FE");
		EXPECT_EQ(hexOf(10000.), "#CDD9FF");
	}

	TEST(ColorTemperature, ReadsBack) {
		for (auto kelvin = minKelvin; kelvin <= maxKelvin; kelvin += 100.) {
			const auto direct = kelvinOf(kelvinToLinear(kelvin));
			ASSERT_TRUE(direct.has_value()) << kelvin;
			EXPECT_NEAR(*direct, kelvin, 0.01) << kelvin;

			const auto hex = hexOf(kelvin);
			const auto rounded = kelvinOf(linearOf(hex));
			ASSERT_TRUE(rounded.has_value()) << kelvin;
			EXPECT_NEAR(*rounded, kelvin, kelvin * 0.007) << kelvin;

			const auto expected = colorBytes(parseHexColor(hex).value());
			const auto actual = colorBytes(linearToSrgb(kelvinToLinear(*rounded)));
			for (auto i = 0uz; i < 3uz; ++i) {
				EXPECT_NEAR(actual[i], expected[i], 2) << kelvin;
			}
		}
	}

	TEST(ColorTemperature, ShownOnlyNearTheCurve) {
		const auto daylight = kelvinToLinear(5600.);
		EXPECT_EQ(shownKelvin(daylight).value_or(0.), 5600.);
		EXPECT_EQ(shownKelvin(dvec3 { daylight.x * 0.1, daylight.y * 0.1, daylight.z * 0.1 }).value_or(0.), 5600.);

		// 2.19 and 2.37 steps off
		EXPECT_NEAR(kelvinOf(linearOf("#FFE1BD")).value_or(0.), 4577.1, 0.05);
		EXPECT_EQ(shownKelvin(linearOf("#FFE1BD")).value_or(0.), 4580.);
		EXPECT_NEAR(kelvinOf(linearOf("#FFB36B")).value_or(0.), 2933.6, 0.05);
		EXPECT_EQ(shownKelvin(linearOf("#FFB36B")).value_or(0.), 2930.);

		// White is 6.29 steps off
		EXPECT_TRUE(kelvinOf(linearOf("#FFFFFF")).has_value());
		EXPECT_FALSE(shownKelvin(linearOf("#FFFFFF")).has_value());
		EXPECT_FALSE(shownKelvin(linearOf("#FF0000")).has_value());
		EXPECT_FALSE(shownKelvin(linearOf("#000000")).has_value());
		EXPECT_FALSE(kelvinOf(linearOf("#000000")).has_value());
	}

	TEST(ColorTemperature, BothSidesOfTheKink) {
		// 2.95 steps off, the minimum around the nearest sample is 6374.7 at 3.14 steps
		EXPECT_NEAR(kelvinOf(linearOf("#FFF4FE")).value_or(0.), 6653.9, 0.05);
		EXPECT_EQ(shownKelvin(linearOf("#FFF4FE")).value_or(0.), 6650.);

		// 2.13 steps off, on the other side
		const auto below = srgbToLinear(dvec3 { 1., 244.94 / 255., 252.80 / 255. });
		EXPECT_EQ(shownKelvin(below).value_or(0.), 6370.);
	}

	TEST(ColorTemperature, TiesGoToTheSmallerSum) {
		// The largest difference alone is the same over a wide range of temperatures
		EXPECT_NEAR(kelvinOf(linearOf("#C0FFC0")).value_or(0.), 4596.7, 0.05);
	}

	TEST(ColorTemperature, StaysInTheRange) {
		// Every distance overflows
		const auto kelvin = kelvinOf(dvec3 { 1., 0.5, -1e305 });
		ASSERT_TRUE(kelvin.has_value());
		EXPECT_GE(*kelvin, minKelvin);
		EXPECT_LE(*kelvin, maxKelvin);
	}
}
