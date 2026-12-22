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
