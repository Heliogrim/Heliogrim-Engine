#include "Utf8String.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
	#include <Windows.h>
#endif

import Engine.Common;
import std;

using namespace hg;

namespace {
	[[nodiscard]] bool isValidUtf8(const std::string_view bytes_);
}

String hg::toByteString(const Utf8StringView text_) {
	return String { reinterpret_cast<const char*>(text_.data()), text_.size() };
}

Opt<Utf8String> hg::fromByteString(const StringView bytes_) {
	const auto view = std::string_view { bytes_.data(), bytes_.size() };
	if (not isValidUtf8(view)) {
		return None;
	}

	return Opt<Utf8String> { Utf8String { reinterpret_cast<const char8_t*>(view.data()), view.size() } };
}

#if defined(_WIN32)
Opt<Utf8String> hg::toUtf8(ref<const std::filesystem::path> path_) {
	const auto& wide = path_.native();
	if (wide.empty()) {
		return Opt<Utf8String> { Utf8String {} };
	}

	if (wide.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return None;
	}

	const auto size = ::WideCharToMultiByte(
		CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr
	);
	if (size <= 0) {
		return None;
	}

	auto result = Utf8String(static_cast<std::size_t>(size), u8'\0');
	const auto written = ::WideCharToMultiByte(
		CP_UTF8, WC_ERR_INVALID_CHARS, wide.c_str(), static_cast<int>(wide.size()),
		reinterpret_cast<char*>(result.data()), size, nullptr, nullptr
	);
	if (written != size) {
		return None;
	}

	std::ranges::replace(result, u8'\\', u8'/');
	return Opt<Utf8String> { std::move(result) };
}

Opt<std::filesystem::path> hg::pathFromUtf8(const Utf8StringView text_) {
	if (text_.empty()) {
		return Opt<std::filesystem::path> { std::filesystem::path {} };
	}

	if (text_.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return None;
	}

	const auto size = ::MultiByteToWideChar(
		CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(text_.data()), static_cast<int>(text_.size()), nullptr, 0
	);
	if (size <= 0) {
		return None;
	}

	auto wide = std::wstring(static_cast<std::size_t>(size), L'\0');
	const auto written = ::MultiByteToWideChar(
		CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(text_.data()), static_cast<int>(text_.size()),
		wide.data(), size
	);
	if (written != size) {
		return None;
	}

	return Opt<std::filesystem::path> { std::filesystem::path { std::move(wide) } };
}
#else
Opt<Utf8String> hg::toUtf8(ref<const std::filesystem::path> path_) {
	const auto& native = path_.native();
	return fromByteString(StringView { native.data(), native.size() });
}

Opt<std::filesystem::path> hg::pathFromUtf8(const Utf8StringView text_) {
	const auto bytes = toByteString(text_);
	if (not isValidUtf8(bytes)) {
		return None;
	}

	return Opt<std::filesystem::path> { std::filesystem::path { bytes } };
}
#endif

/**/

namespace {
	/** Byte-level UTF-8 validation: rejects overlongs, surrogates, > U+10FFFF, truncation. */
	[[nodiscard]] bool isValidUtf8(const std::string_view bytes_) {
		const auto size = bytes_.size();
		auto i = std::size_t {};
		while (i < size) {
			const auto b = static_cast<unsigned char>(bytes_[i]);
			std::size_t len;
			std::uint32_t cp;

			if (b < 0x80u) {
				++i;
				continue;
			} else if (b >= 0xC2u && b <= 0xDFu) {
				len = 2uLL;
				cp = b & 0x1Fu;
			} else if (b >= 0xE0u && b <= 0xEFu) {
				len = 3uLL;
				cp = b & 0x0Fu;
			} else if (b >= 0xF0u && b <= 0xF4u) {
				len = 4uLL;
				cp = b & 0x07u;
			} else {
				return false;
			}
			if (i + len > size) {
				return false;
			}

			for (auto k = std::size_t { 1uLL }; k < len; ++k) {
				const auto c = static_cast<unsigned char>(bytes_[i + k]);
				if ((c & 0xC0u) != 0x80u) {
					return false;
				}

				cp = (cp << 6u) | (c & 0x3Fu);
			}
			if ((len == 3uLL && cp < 0x800u) || (len == 4uLL && cp < 0x10000u) || cp > 0x10FFFFu ||
				(cp >= 0xD800u && cp <= 0xDFFFu)) {
				return false;
			}

			i += len;
		}

		return true;
	}
}
