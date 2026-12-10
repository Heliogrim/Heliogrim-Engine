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
}
