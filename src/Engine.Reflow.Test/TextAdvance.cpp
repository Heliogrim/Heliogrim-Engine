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

	TEST(TextAdvance, EllipsizeKeepsTextInItsOwnWidth) {
		/* A width a rounding step below the text, as a layout hands it back. */
		constexpr auto width = 30.F - 0.005F;

		EXPECT_EQ(ellipsize("abc", false, width, fakeAdvance), "abc");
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

	static f32 evenAdvance(const u32) {
		return 10.F;
	}

	[[nodiscard]] static std::vector<std::pair<f32, f32>> matchesOf(const StringView line_, const StringView part_) {

		auto spans = std::vector<std::pair<f32, f32>> {};
		const auto has = visitMatches(
			line_,
			part_,
			evenAdvance,
			[&spans](const std::pair<f32, f32> span_) { spans.emplace_back(span_); }
		);

		EXPECT_EQ(has, not spans.empty());
		return spans;
	}

	TEST(TextAdvance, VisitMatchesFindsEveryOccurrence) {
		using span = std::pair<f32, f32>;
		EXPECT_EQ(matchesOf("Mat mat", "MAT"), (std::vector<span> { { 0.F, 30.F }, { 40.F, 70.F } }));
	}

	TEST(TextAdvance, VisitMatchesWithoutAPartIsFalse) {
		ASSERT_EQ(matchesOf("Material", "mat").size(), 1uz);
		EXPECT_TRUE(matchesOf("Material", "").empty());
		EXPECT_TRUE(matchesOf("Material", "xyz").empty());
	}

	TEST(TextAdvance, VisitMatchesCountsCodePoints) {
		using span = std::pair<f32, f32>;
		EXPECT_EQ(matchesOf("\u00B0ab", "b"), (std::vector<span> { { 20.F, 30.F } }));
	}

	TEST(TextAdvance, MarkKeepsItsEdge) {
		using span = std::pair<f32, f32>;
		EXPECT_EQ(markSpanX({ 0.F, 10.F }, 0.F, 50.F), (span { -1.F, 11.F }));
		EXPECT_EQ(markSpanX({ 40.F, 50.F }, 0.F, 50.F), (span { 39.F, 51.F }));
	}

	TEST(TextAdvance, MarkFollowsTheShift) {
		using span = std::pair<f32, f32>;
		EXPECT_EQ(markSpanX({ 0.F, 30.F }, 35.F, 100.F), (span { 34.F, 66.F }));
	}

	TEST(TextAdvance, MarkOutsideIsEmpty) {

		const auto inside = markSpanX({ 60.F, 70.F }, -20.F, 50.F);
		ASSERT_LT(inside.first, inside.second);

		const auto outside = markSpanX({ 60.F, 70.F }, 0.F, 50.F);
		EXPECT_EQ(outside.first, outside.second);

		const auto before = markSpanX({ 0.F, 10.F }, -20.F, 50.F);
		EXPECT_EQ(before.first, before.second);
	}

	TEST(TextAdvance, TouchingMatchesMakeOneSpan) {

		using span = std::pair<f32, f32>;
		EXPECT_EQ(matchesOf("aaaa", "aa"), (std::vector<span> { { 0.F, 40.F } }));
		EXPECT_EQ(matchesOf("aa aa", "aa"), (std::vector<span> { { 0.F, 20.F }, { 30.F, 50.F } }));
	}

	TEST(TextAdvance, CutPartMarksTheEllipsis) {

		using span = std::pair<f32, f32>;
		const auto cut = ellipsize("Material", false, 50.F, evenAdvance);

		const auto marksOf = [&cut](const StringView part_) {
			auto spans = std::vector<span> {};
			visitMarks(cut, "Material", part_, evenAdvance, [&spans](const span span_) { spans.emplace_back(span_); });
			return spans;
		};

		EXPECT_EQ(marksOf("rial"), (std::vector<span> { { 40.F, 50.F } }));
		EXPECT_EQ(marksOf("mat"), (std::vector<span> { { 0.F, 30.F } }));
		EXPECT_TRUE(marksOf("wood").empty());
		EXPECT_TRUE(marksOf("").empty());
	}

	TEST(TextAdvance, TextStaysOnOneLineInItsOwnWidth) {

		// Whole pixel advances scaled to 11.5, as FreeType fonts give them:
		// words summed apart exceed the whole sum by one step
		auto font = Font {};
		font._sizes.push_back(12u);
		const auto glyphs = {
			std::pair { '4', 6.F }, { ' ', 3.F }, { 'h', 7.F }, { 'i', 3.F }, { 't', 3.F }, { 's', 5.F }
		};
		for (const auto& [glyph, advance] : glyphs) {
			font._glyphs.insert(
				{ font.encodeKey(glyph, 12u),
					new FontGlyph { { 6uL, 8uL }, { 0, 8 }, advance, { 0.F, 0.F }, { 1.F, 1.F } } }
			);
		}

		constexpr auto text = StringView { "4 hits" };
		const auto advance = fontAdvance(font, 11.5F);
		const auto width = advanceTo(text, text.size(), advance);

		EXPECT_EQ(lineCount(text, width, advance), 1u);
		EXPECT_EQ(lineCount(text, width - 1.F, advance), 2u);

		EXPECT_EQ(lineCount("", 30.F, evenAdvance), 0u);
		// Summed widths may differ by rounding, a real overflow wraps
		EXPECT_EQ(lineCount("ab cd", 49.995F, evenAdvance), 1u);
		EXPECT_EQ(lineCount("ab cd", 49.98F, evenAdvance), 2u);
		EXPECT_EQ(lineCount("ab-cd", 30.F, evenAdvance), 2u);
		EXPECT_EQ(lineCount("ab_cd", 30.F, evenAdvance), 2u);
		EXPECT_EQ(lineCount("ab\u3000cd", 30.F, evenAdvance), 1u);
		EXPECT_EQ(lineCount("abcdef", 30.F, evenAdvance), 1u);
		EXPECT_EQ(lineCount("abcdef gh", 30.F, evenAdvance), 2u);
	}
}
