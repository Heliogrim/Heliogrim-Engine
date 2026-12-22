#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	/** Raw bytes of the text; the byte string is only valid UTF-8 if it came from one. */
	[[nodiscard]] extern String toByteString(const Utf8StringView text_);

	/** `None` unless the bytes are valid UTF-8. */
	[[nodiscard]] extern Opt<Utf8String> fromByteString(const StringView bytes_);

	/** Total windows-1252 decode (WHATWG table; undefined 0x81/0x8D/0x8F/0x90/0x9D map to the C1 code point). */
	[[nodiscard]] extern Utf8String fromCp1252(const StringView bytes_);

	/** UTF-8 with generic separators; `None` on lone surrogates or non-UTF-8 bytes. */
	[[nodiscard]] extern Opt<Utf8String> toUtf8(ref<const std::filesystem::path> path_);

	/** `None` on invalid UTF-8. */
	[[nodiscard]] extern Opt<std::filesystem::path> pathFromUtf8(const Utf8StringView text_);

	inline constexpr u32 utf8Replacement = 0xFFFDu;

	/**
	 * Decodes one code point at offset_ and advances it; invalid or truncated input yields utf8Replacement and advances one byte.
	 * At offset_ >= size it yields utf8Replacement without advancing.
	 */
	[[nodiscard]] extern u32 decodeUtf8(const StringView bytes_, ref<String::size_type> offset_) noexcept;

	/** End of the unit decodeUtf8 reads at offset_; size at or past the end. */
	[[nodiscard]] extern String::size_type nextUtf8Boundary(const StringView bytes_, const String::size_type offset_) noexcept;

	/** Start of the decodeUtf8 unit ending at offset_ (or containing the byte before it); 0 at the start. */
	[[nodiscard]] extern String::size_type prevUtf8Boundary(const StringView bytes_, const String::size_type offset_) noexcept;

	/** Surrogates and values above U+10FFFF are appended as utf8Replacement. */
	extern void appendUtf8(ref<String> out_, const u32 codePoint_);
}
