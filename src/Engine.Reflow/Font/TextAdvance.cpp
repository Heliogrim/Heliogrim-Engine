#include "TextAdvance.hpp"

#include <Engine.Common/String/Utf8String.hpp>

using namespace hg::engine::reflow;
using namespace hg;

GlyphAdvanceFn hg::engine::reflow::fontAdvance(ref<const Font> font_, const f32 fontSize_) {

	const auto fss = font_.nextFontSize(static_cast<u32>(fontSize_));
	const auto scale = fontSize_ / static_cast<f32>(fss);

	return [&font_, fss, scale](const u32 codePoint_) {
		const auto glyph = font_.glyphOrFallback(codePoint_, fss);
		return glyph != nullptr ? glyph->_advance * scale : 0.F;
	};
}

f32 hg::engine::reflow::advanceTo(const StringView text_, const String::size_type byteEnd_, ref<const GlyphAdvanceFn> advance_) {

	auto sum = f32 { 0.F };
	for (auto offset = String::size_type { 0uz }; offset < text_.size() && offset < byteEnd_;) {
		sum += advance_(decodeUtf8(text_, offset));
	}

	return sum;
}

bool hg::engine::reflow::isBreakPoint(const u32 codePoint_) noexcept {
	return codePoint_ < 0x80u && (std::isspace(static_cast<int>(codePoint_)) || codePoint_ == '-' || codePoint_ == '_');
}

u32 hg::engine::reflow::lineCount(const StringView text_, const f32 width_, FnRef<f32(u32)> advance_) {

	auto lines = text_.empty() ? u32 { 0u } : u32 { 1u };
	auto lss = f32 { 0.F };
	auto fwd = f32 { 0.F };

	for (auto offset = String::size_type { 0uz }; offset < text_.size();) {

		const auto code = decodeUtf8(text_, offset);
		lss += advance_(code);

		if (wrapsBefore(fwd, lss, width_)) {
			++lines;
			fwd = 0.F;
		}

		if (isBreakPoint(code)) {
			fwd += lss;
			lss = 0.F;
		}
	}

	return lines;
}

String::size_type hg::engine::reflow::byteIndexAt(const StringView text_, const f32 x_, ref<const GlyphAdvanceFn> advance_) {

	auto sum = f32 { 0.F };
	for (auto offset = String::size_type { 0uz }; offset < text_.size();) {

		const auto start = offset;
		const auto advance = advance_(decodeUtf8(text_, offset));

		if (x_ < sum + advance / 2.F) {
			return start;
		}

		sum += advance;
	}

	return text_.size();
}

String hg::engine::reflow::ellipsize(const StringView text_, const bool front_, const f32 width_, ref<const GlyphAdvanceFn> advance_) {

	const auto total = advanceTo(text_, text_.size(), advance_);
	if (fitsWidth(total, width_)) {
		return String { text_ };
	}

	const auto budget = width_ - advanceTo(ellipsisMark, ellipsisMark.size(), advance_);
	if (budget < 0.F) {
		return String {};
	}

	/**/

	auto offset = String::size_type { 0uz };
	if (front_) {

		// Drop leading code points until the rest fits
		for (auto rest = total; rest > budget && offset < text_.size();) {
			rest -= advance_(decodeUtf8(text_, offset));
		}

		return String { ellipsisMark }.append(text_.substr(offset));
	}

	for (auto sum = f32 { 0.F }; offset < text_.size();) {

		const auto start = offset;
		sum += advance_(decodeUtf8(text_, offset));

		if (sum > budget) {
			offset = start;
			break;
		}
	}

	return String { text_.substr(0uz, offset) }.append(ellipsisMark);
}

std::pair<f32, f32> hg::engine::reflow::clipSpanX(const f32 x0_, const f32 x1_, const f32 width_) noexcept {

	const auto width = std::max(width_, 0.F);
	const auto left = std::clamp(x0_, 0.F, width);

	return { left, std::clamp(x1_, left, width) };
}

bool hg::engine::reflow::visitMatches(
	const StringView line_,
	const StringView part_,
	ref<const GlyphAdvanceFn> advance_,
	FnRef<void(std::pair<f32, f32>)> visit_
) {

	if (part_.empty()) {
		return false;
	}

	auto at = findIgnoringCase(line_, part_);
	const auto found = at.has_value();
	while (at.has_value()) {

		const auto from = *at;
		auto to = from + part_.size();
		// Touching matches make one span, two marks would overlap
		for (at = findIgnoringCase(line_, part_, to); at == to; at = findIgnoringCase(line_, part_, to)) {
			to += part_.size();
		}

		visit_({ advanceTo(line_, from, advance_), advanceTo(line_, to, advance_) });
	}

	return found;
}

void hg::engine::reflow::visitMarks(
	const StringView line_,
	const StringView text_,
	const StringView part_,
	ref<const GlyphAdvanceFn> advance_,
	FnRef<void(std::pair<f32, f32>)> visit_
) {

	// A match that was cut away is marked at the ellipsis
	if (not visitMatches(line_, part_, advance_, visit_) && not part_.empty() && findIgnoringCase(text_, part_)) {
		visitMatches(line_, ellipsisMark, advance_, visit_);
	}
}

std::pair<f32, f32> hg::engine::reflow::markSpanX(
	const std::pair<f32, f32> span_,
	const f32 shift_,
	const f32 width_
) noexcept {

	const auto [from, to] = clipSpanX(span_.first + shift_, span_.second + shift_, width_);
	if (from >= to) {
		return {};
	}

	return { from - 1.F, to + 1.F };
}

std::pair<f32, f32> hg::engine::reflow::caretSpanX(const f32 x_, const f32 width_) noexcept {

	// Less than 1 px left of the box is the floored pen at column 0, which keeps the full caret
	const auto left = x_ <= -1.F || x_ > width_ ? x_ : std::max(std::min(x_, width_ - 1.F), 0.F);

	return clipSpanX(left, left + 1.F, width_);
}

f32 hg::engine::reflow::scrollToCaret(const f32 scroll_, const f32 caretX_, const f32 textWidth_, const f32 width_) noexcept {

	// Not std::max, which would pass a NaN width on
	const auto width = width_ > 0.F ? width_ : 0.F;
	const auto scroll = std::clamp(scroll_, caretX_ - width, caretX_);

	return std::clamp(scroll, 0.F, std::max(textWidth_ - width, 0.F));
}
