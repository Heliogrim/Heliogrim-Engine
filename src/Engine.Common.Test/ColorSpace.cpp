#include "pch.h"

/**/

import Engine.Common;

using namespace hg::math;
using namespace hg;

namespace hg::test {
	static void expectColor(ref<const dvec3> actual_, ref<const dvec3> expected_) {
		constexpr auto tolerance = 1e-12;
		EXPECT_NEAR(actual_.x, expected_.x, tolerance);
		EXPECT_NEAR(actual_.y, expected_.y, tolerance);
		EXPECT_NEAR(actual_.z, expected_.z, tolerance);
	}

	TEST(ColorSpace, KnownValues) {
		constexpr auto tolerance = 1e-6;
		EXPECT_NEAR(srgbToLinear(128. / 255.), 0.2158605, tolerance);
		EXPECT_NEAR(srgbToLinear(0.5), 0.2140411, tolerance);
		EXPECT_NEAR(linearToSrgb(0.2140411), 0.5, tolerance);

		EXPECT_EQ(srgbToLinear(0.), 0.);
		EXPECT_EQ(srgbToLinear(1.), 1.);
		EXPECT_EQ(linearToSrgb(0.), 0.);
		EXPECT_EQ(linearToSrgb(1.), 1.);

		const auto encoded = dvec3 { 0., 128. / 255., 1. };
		const auto linear = dvec3 { 0., srgbToLinear(128. / 255.), 1. };
		expectColor(srgbToLinear(encoded), linear);
		expectColor(linearToSrgb(linear), encoded);
	}

	TEST(ColorSpace, EveryByteComesBack) {
		for (auto byte = 0; byte < 256; ++byte) {
			const auto value = linearToSrgb(srgbToLinear(byte / 255.));
			EXPECT_EQ(formatHexColor(dvec3 { value, value, value }), std::format("#{0:02X}{0:02X}{0:02X}", byte));
		}
	}

	TEST(ColorSpace, BytesClampAndRound) {
		const auto bytes = colorBytes(dvec3 { -1., 2., std::numeric_limits<f64>::quiet_NaN() });
		EXPECT_EQ(bytes, (Array<u8, 3> { 0u, 255u, 0u }));
		EXPECT_EQ(formatHexColor(dvec3 { 1., 225. / 255., 188.6 / 255. }), "#FFE1BD");
	}

	TEST(ColorSpace, HsvKnownValues) {
		expectColor(hsvToRgb(dvec3 { 30., 0.5, 0.8 }), dvec3 { 0.8, 0.6, 0.4 });
		expectColor(rgbToHsv(dvec3 { 1., 0.5, 0.25 }), dvec3 { 20., 0.75, 1. });
		expectColor(hsvToRgb(dvec3 { 20., 0.75, 1. }), dvec3 { 1., 0.5, 0.25 });

		// One per largest channel, and a hue below zero before the wrap
		expectColor(rgbToHsv(dvec3 { 0., 1., 0.5 }), dvec3 { 150., 1., 1. });
		expectColor(rgbToHsv(dvec3 { 0., 0.5, 1. }), dvec3 { 210., 1., 1. });
		expectColor(rgbToHsv(dvec3 { 1., 0., 0.5 }), dvec3 { 330., 1., 1. });

		expectColor(hsvToRgb(dvec3 { 360., 1., 1. }), dvec3 { 1., 0., 0. });
		expectColor(hsvToRgb(dvec3 { -30., 1., 1. }), dvec3 { 1., 0., 0.5 });
	}

	TEST(ColorSpace, GreyHasNoHue) {
		expectColor(rgbToHsv(dvec3 { 0.5, 0.5, 0.5 }), dvec3 { 0., 0., 0.5 });
		expectColor(rgbToHsv(dvec3 { 0., 0., 0. }), dvec3 { 0., 0., 0. });
	}

	TEST(ColorSpace, TintAndStrength) {
		const auto color = dvec3 { 0.2, 0.1, 0.05 };
		EXPECT_EQ(strengthOf(color), 0.2);

		const auto tint = tintOf(color);
		ASSERT_TRUE(tint.has_value());
		expectColor(*tint, dvec3 { 1., 0.5, 0.25 });

		constexpr auto nan = std::numeric_limits<f64>::quiet_NaN();
		constexpr auto infinity = std::numeric_limits<f64>::infinity();
		EXPECT_FALSE(tintOf(dvec3 { 0., 0., 0. }).has_value());
		EXPECT_FALSE(tintOf(dvec3 { -1., -0.5, -0.25 }).has_value());
		EXPECT_FALSE(tintOf(dvec3 { nan, 0.5, 0.5 }).has_value());
		EXPECT_FALSE(tintOf(dvec3 { 0.5, nan, 0.5 }).has_value());
		EXPECT_FALSE(tintOf(dvec3 { infinity, 0.5, 0.5 }).has_value());
		EXPECT_FALSE(tintOf(dvec3 { 1., -infinity, 0. }).has_value());
		EXPECT_TRUE(std::isnan(strengthOf(dvec3 { 0.5, nan, 0.5 })));
	}

	TEST(ColorSpace, HexForms) {
		struct Form {
			StringView text;
			StringView parsed;
		};

		// An empty result is no colour
		constexpr Form forms[] {
			{ "FFE1BD", "#FFE1BD" },
			{ "#ffe1bd", "#FFE1BD" },
			{ " #fed ", "#FFEEDD" },
			{ "123", "#112233" },
			{ "", "" },
			{ "  ", "" },
			{ "#", "" },
			{ "#ff", "" },
			{ "#ffff", "" },
			{ "#gg0000", "" },
			{ "#00000g", "" },
			{ "#ffe1bd0", "" },
			{ "#ff e1b", "" },
			{ "##fed", "" },
			{ "-12345", "" },
			{ "0x1234", "" }
		};

		for (const auto& [text, parsed] : forms) {
			const auto color = parseHexColor(text);
			EXPECT_EQ(color.has_value() ? formatHexColor(*color) : String {}, parsed) << '"' << text << '"';
		}
	}
}
