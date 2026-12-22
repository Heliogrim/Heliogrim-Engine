#include "pch.h"

/**/

import Engine.Common;
import Engine.Reflow;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	static f32 fakeAdvance(const u32 codePoint_) {
		return codePoint_ < 0x80u ? 10.F : 20.F;
	}

	TEST(TextAdvance, AdvanceToSumsCodePointAdvances) {
		const auto text = StringView { "a\xC3\xA4" "b" };

		EXPECT_EQ(advanceTo(text, 0uz, fakeAdvance), 0.F);
		EXPECT_EQ(advanceTo(text, 1uz, fakeAdvance), 10.F);
		EXPECT_EQ(advanceTo(text, 3uz, fakeAdvance), 30.F);
		EXPECT_EQ(advanceTo(text, 4uz, fakeAdvance), 40.F);
	}

	TEST(TextAdvance, ByteIndexAtSnapsToNearestBoundary) {
		const auto text = StringView { "a\xC3\xA4" "b" };

		EXPECT_EQ(byteIndexAt(text, 4.F, fakeAdvance), 0uz);
		EXPECT_EQ(byteIndexAt(text, 6.F, fakeAdvance), 1uz);
		EXPECT_EQ(byteIndexAt(text, 19.F, fakeAdvance), 1uz);
		EXPECT_EQ(byteIndexAt(text, 21.F, fakeAdvance), 3uz);
		EXPECT_EQ(byteIndexAt(text, -5.F, fakeAdvance), 0uz);
		EXPECT_EQ(byteIndexAt(text, 99.F, fakeAdvance), 4uz);
	}

	TEST(TextAdvance, EmptyTextIsZero) {
		EXPECT_EQ(advanceTo(StringView {}, 0uz, fakeAdvance), 0.F);
		EXPECT_EQ(byteIndexAt(StringView {}, 5.F, fakeAdvance), 0uz);
	}

	TEST(TextAdvance, EllipsizeEndKeepsPrefix) {
		const auto cut = ellipsize("abcdefgh", false, 55.F, fakeAdvance);

		EXPECT_EQ(cut, "abc\xE2\x80\xA6");
		EXPECT_LE(advanceTo(cut, cut.size(), fakeAdvance), 55.F);
	}

	TEST(TextAdvance, EllipsizeFrontKeepsSuffix) {
		EXPECT_EQ(ellipsize("abcdefgh", true, 55.F, fakeAdvance), "\xE2\x80\xA6" "fgh");
	}

	TEST(TextAdvance, EllipsizeKeepsFittingText) {
		EXPECT_EQ(ellipsize("abc", false, 30.F, fakeAdvance), "abc");
		EXPECT_EQ(ellipsize("abc", true, 30.F, fakeAdvance), "abc");
	}

	TEST(TextAdvance, EllipsizeNeverSplitsCodePoints) {
		EXPECT_EQ(ellipsize("a\xC3\xA4" "bc", false, 45.F, fakeAdvance), "a\xE2\x80\xA6");
		EXPECT_EQ(ellipsize("ab\xC3\xA4" "c", true, 45.F, fakeAdvance), "\xE2\x80\xA6" "c");
		EXPECT_EQ(ellipsize("abc\xC3\xA4", true, 45.F, fakeAdvance), "\xE2\x80\xA6\xC3\xA4");
	}

	TEST(TextAdvance, EllipsizeTooNarrowIsEmpty) {
		EXPECT_EQ(ellipsize("abc", false, 15.F, fakeAdvance), "");
		EXPECT_EQ(ellipsize("abc", true, 15.F, fakeAdvance), "");
	}

	TEST(TextAdvance, ControlCharactersDrawNothingAndAdvanceZero) {
		Font font {};
		font._sizes.push_back(12u);

		const auto fallback = new FontGlyph {};
		font._glyphs.insert({ font.encodeKey('?', 12u), fallback });

		for (const u32 code : { 0x00u, 0x09u, 0x1Fu }) {
			EXPECT_FALSE(hasGlyph(code));
			EXPECT_EQ(font.glyphOrFallback(code, 12u), nullptr);
		}

		EXPECT_TRUE(hasGlyph(0x20u));
		EXPECT_TRUE(hasGlyph(0x3Fu));
		EXPECT_EQ(font.glyphOrFallback(0x4E00u, 12u).get(), fallback);
	}

	TEST(TextAdvance, GlyphOrFallbackPrefersTheFontsOwnGlyph) {
		Font font {};
		font._sizes.push_back(12u);

		const auto own = new FontGlyph {};
		font._glyphs.insert({ font.encodeKey('A', 12u), own });

		// No '?' in this font, so a missing glyph has no fallback
		EXPECT_EQ(font.glyphOrFallback('B', 12u), nullptr);

		font._glyphs.insert({ font.encodeKey('?', 12u), new FontGlyph {} });
		EXPECT_EQ(font.glyphOrFallback('A', 12u).get(), own);
	}

	TEST(TextAdvance, FontAdvanceScalesAndIsZeroWithoutGlyph) {
		Font font {};
		font._sizes.push_back(12u);

		const auto advance = fontAdvance(font, 24.F);
		EXPECT_EQ(advance('A'), 0.F);

		const auto glyph = new FontGlyph {};
		glyph->_advance = 5.F;
		font._glyphs.insert({ font.encodeKey('?', 12u), glyph });

		EXPECT_EQ(advance('A'), 10.F);
		EXPECT_EQ(advance(0x09u), 0.F);
	}

	TEST(TextAdvance, ScrollFollowsCaretPastRightEdge) {
		const auto scroll = scrollToCaret(0.F, 100.F, 100.F, 50.F);
		EXPECT_EQ(scroll, 50.F);
		EXPECT_GE(100.F - scroll, 0.F);
		EXPECT_LE(100.F - scroll, 50.F);

		const auto next = scrollToCaret(50.F, 110.F, 110.F, 50.F);
		EXPECT_EQ(next, 60.F);
		EXPECT_GE(110.F - next, 0.F);
		EXPECT_LE(110.F - next, 50.F);
	}

	TEST(TextAdvance, ScrollTreatsNanWidthAsZero) {
		EXPECT_EQ(scrollToCaret(0.F, 80.F, 110.F, std::numeric_limits<f32>::quiet_NaN()), 80.F);
	}

	TEST(TextAdvance, ScrollStaysWhileCaretInside) {
		const auto scroll = scrollToCaret(60.F, 80.F, 110.F, 50.F);
		EXPECT_EQ(scroll, 60.F);
		EXPECT_GE(80.F - scroll, 0.F);
		EXPECT_LE(80.F - scroll, 50.F);
	}

	TEST(TextAdvance, ScrollReturnsOnHome) {
		const auto scroll = scrollToCaret(60.F, 0.F, 110.F, 50.F);
		EXPECT_EQ(scroll, 0.F);
		EXPECT_GE(0.F - scroll, 0.F);
		EXPECT_LE(0.F - scroll, 50.F);
	}

	TEST(TextAdvance, ScrollIsZeroWhenTextFits) {
		const auto scroll = scrollToCaret(30.F, 20.F, 40.F, 50.F);
		EXPECT_EQ(scroll, 0.F);
		EXPECT_GE(20.F - scroll, 0.F);
		EXPECT_LE(20.F - scroll, 50.F);
	}

	TEST(TextAdvance, ScrollClampsWhenTextShrinks) {
		const auto scroll = scrollToCaret(60.F, 70.F, 70.F, 50.F);
		EXPECT_EQ(scroll, 20.F);
		EXPECT_GE(70.F - scroll, 0.F);
		EXPECT_LE(70.F - scroll, 50.F);
	}

	TEST(TextAdvance, ScrollFollowsShrinkingBox) {
		const auto scroll = scrollToCaret(50.F, 100.F, 100.F, 30.F);
		EXPECT_EQ(scroll, 70.F);
		EXPECT_GE(100.F - scroll, 0.F);
		EXPECT_LE(100.F - scroll, 30.F);
	}
}
