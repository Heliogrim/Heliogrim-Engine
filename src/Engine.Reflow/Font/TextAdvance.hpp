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

	/** Code point boundary nearest to x_ (midpoint rule), clamped to [0, size]. */
	[[nodiscard]] extern String::size_type byteIndexAt(const StringView text_, const f32 x_, ref<const GlyphAdvanceFn> advance_);

	/**
	 * text_ unchanged when it fits width_; else the longest prefix + mark (front_ false) or mark + longest suffix (front_ true) that fits;
	 * empty when the mark alone does not fit. Cuts on code point boundaries.
	 */
	[[nodiscard]] extern String ellipsize(const StringView text_, const bool front_, const f32 width_, ref<const GlyphAdvanceFn> advance_);

	/** [x0_, x1_] clamped to [0, width_]; empty (first == second) when fully outside. */
	[[nodiscard]] extern std::pair<f32, f32> clipSpanX(const f32 x0_, const f32 x1_, const f32 width_) noexcept;

	/** 1 px caret at x_: kept inside at x_ == width_, empty past it. */
	[[nodiscard]] extern std::pair<f32, f32> caretSpanX(const f32 x_, const f32 width_) noexcept;

	/** Smallest change of scroll_ that puts caretX_ - scroll inside [0, width_], clamped to [0, max(0, textWidth_ - width_)]. */
	[[nodiscard]] extern f32 scrollToCaret(const f32 scroll_, const f32 caretX_, const f32 textWidth_, const f32 width_) noexcept;
}
