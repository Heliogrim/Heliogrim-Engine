#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void addH(ref<Font> font_, const u32 size_, const s32 bearingY_);
}

namespace hg::test {
	TEST(FontMetrics, DescentScalesTheGBelowBaseline) {
		Font font {};
		font._sizes.push_back(12uL);
		const auto key = font.encodeKey(static_cast<GlyphCode>('g'), 12uL);
		font._glyphs.insert({ key, new FontGlyph { { 6uL, 12uL }, { 0, 8 }, 6.F, { 0.F, 0.F }, { 1.F, 1.F } } });

		EXPECT_FLOAT_EQ(font.descent(13.F), 4.F * 13.F / 12.F);
	}

	TEST(FontMetrics, DescentFallsBackWithoutG) {
		Font font {};
		EXPECT_FLOAT_EQ(font.descent(13.F), 0.25F * 13.F);

		font._sizes.push_back(12uL);
		EXPECT_FLOAT_EQ(font.descent(13.F), 0.25F * 13.F);
	}

	TEST(FontMetrics, CapHeightScalesTheHBearing) {
		Font font {};
		addH(font, 12uL, 8);

		EXPECT_FLOAT_EQ(font.capHeight(13.F), 8.6666667F);
	}

	TEST(FontMetrics, CapHeightFallsBackWithoutH) {
		Font font {};
		EXPECT_FLOAT_EQ(font.capHeight(13.F), 0.7F * 13.F);

		font._sizes.push_back(12uL);
		EXPECT_FLOAT_EQ(font.capHeight(13.F), 0.7F * 13.F);
	}

	TEST(FontMetrics, BaselineCentresTheCapBand) {
		Font font {};
		addH(font, 12uL, 8);

		EXPECT_FLOAT_EQ(font.baselineOffset(13.F, 13.F), 10.833333F);
	}

	TEST(FontMetrics, CapBandCentredForThemeSizes) {
		Font font {};
		addH(font, 24uL, 17);
		addH(font, 16uL, 11);
		addH(font, 12uL, 8);

		for (const auto fontSize : { 12.F, 13.F, 16.F, 24.F }) {
			const auto baseline = std::round(font.baselineOffset(fontSize, fontSize));
			const auto capTop = baseline - font.capHeight(fontSize);

			EXPECT_LE(std::abs((capTop + baseline) / 2.F - fontSize / 2.F), 0.5F) << fontSize;
		}
	}
}

/**/

namespace {
	void addH(ref<Font> font_, const u32 size_, const s32 bearingY_) {
		font_._sizes.push_back(size_);
		const auto key = font_.encodeKey(static_cast<GlyphCode>('H'), size_);
		const auto height = static_cast<u32>(bearingY_);
		font_._glyphs.insert({ key, new FontGlyph { { 6uL, height }, { 0, bearingY_ }, 6.F, { 0.F, 0.F }, { 1.F, 1.F } } });
	}
}
