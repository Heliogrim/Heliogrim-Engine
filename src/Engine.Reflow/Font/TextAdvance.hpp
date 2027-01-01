#pragma once

#include "Font.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	using GlyphAdvanceFn = std::function<f32(u32 codePoint_)>;

	/** U+2026 */
	inline constexpr StringView ellipsisMark = "\xE2\x80\xA6"sv;

	/** False for control characters below 0x20: they draw nothing and advance 0. */
	[[nodiscard]] constexpr bool hasGlyph(const u32 codePoint_) noexcept {
		return codePoint_ >= 0x20u;
	}

	/** Advance at fontSize_ through Font::glyphOrFallback, 0 without a glyph; refers to font_, which must outlive it. */
	[[nodiscard]] extern GlyphAdvanceFn fontAdvance(ref<const Font> font_, const f32 fontSize_);

	[[nodiscard]] extern f32 advanceTo(const StringView text_, const String::size_type byteEnd_, ref<const GlyphAdvanceFn> advance_);

	/** A line may wrap after a blank, '-' or '_'. */
	[[nodiscard]] extern bool isBreakPoint(const u32 codePoint_) noexcept;

	/** Widths summed in another order differ by float rounding; a line this much too wide still fits. */
	inline constexpr auto lineFitTolerance = f32 { 0.01F };

	[[nodiscard]] constexpr bool fitsWidth(const f32 extent_, const f32 width_) noexcept {
		return extent_ <= width_ + lineFitTolerance;
	}

	/** True when a part goes to the next line; the first part of a line stays on it. */
	[[nodiscard]] constexpr bool wrapsBefore(const f32 lineExtent_, const f32 partExtent_, const f32 width_) noexcept {
		return lineExtent_ > 0.F && not fitsWidth(lineExtent_ + partExtent_, width_);
	}

	/** Lines of text_ wrapped at width_, 0 for an empty text. */
	[[nodiscard]] extern u32 lineCount(const StringView text_, const f32 width_, FnRef<f32(u32)> advance_);

	/** Code point boundary nearest to x_ (midpoint rule), clamped to [0, size]. */
	[[nodiscard]] extern String::size_type byteIndexAt(const StringView text_, const f32 x_, ref<const GlyphAdvanceFn> advance_);

	/**
	 * text_ unchanged when it fits width_; else the longest prefix + mark (front_ false) or mark + longest suffix (front_ true) that fits;
	 * empty when the mark alone does not fit. Cuts on code point boundaries.
	 */
	[[nodiscard]] extern String ellipsize(const StringView text_, const bool front_, const f32 width_, ref<const GlyphAdvanceFn> advance_);

	/** [x0_, x1_] clamped to [0, width_]; empty (first == second) when fully outside. */
	[[nodiscard]] extern std::pair<f32, f32> clipSpanX(const f32 x0_, const f32 x1_, const f32 width_) noexcept;

	/**
	 * The x span of each run of matches in line_, from the start of the line.
	 * False without one, also for an empty part.
	 */
	extern bool visitMatches(
		const StringView line_,
		const StringView part_,
		ref<const GlyphAdvanceFn> advance_,
		FnRef<void(std::pair<f32, f32>)> visit_
	);

	/** visitMatches on line_, which is text_ as drawn: a match that was cut away is visited at the ellipsis. */
	extern void visitMarks(
		const StringView line_,
		const StringView text_,
		const StringView part_,
		ref<const GlyphAdvanceFn> advance_,
		FnRef<void(std::pair<f32, f32>)> visit_
	);

	/** span_ moved by shift_, clipped to [0, width_], then 1 px wider on both sides; empty when fully outside. */
	[[nodiscard]] extern std::pair<f32, f32> markSpanX(
		const std::pair<f32, f32> span_,
		const f32 shift_,
		const f32 width_
	) noexcept;

	/** 1 px caret at x_: kept inside at x_ == width_, empty past it. */
	[[nodiscard]] extern std::pair<f32, f32> caretSpanX(const f32 x_, const f32 width_) noexcept;

	/** Smallest change of scroll_ that puts caretX_ - scroll inside [0, width_], clamped to [0, max(0, textWidth_ - width_)]. */
	[[nodiscard]] extern f32 scrollToCaret(const f32 scroll_, const f32 caretX_, const f32 textWidth_, const f32 width_) noexcept;
}
