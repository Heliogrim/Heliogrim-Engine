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
	/** Byte length of the sequence starting at offset_ (< size), or 0 if it is invalid or truncated. */
	[[nodiscard]] String::size_type decodeSequence(const StringView bytes_, const String::size_type offset_, ref<u32> codePoint_) noexcept;

	[[nodiscard]] bool isValidUtf8(const StringView bytes_) noexcept;

	[[nodiscard]] bool isContinuationByte(const char byte_) noexcept;
}

String hg::toByteString(const Utf8StringView text_) {
	return String { reinterpret_cast<ptr<const char>>(text_.data()), text_.size() };
}

Opt<Utf8String> hg::fromByteString(const StringView bytes_) {
	if (not isValidUtf8(bytes_)) {
		return None;
	}

	return SomeVal<Utf8String>(Utf8String(bytes_.begin(), bytes_.end()));
}

Utf8String hg::fromCp1252(const StringView bytes_) {
	constexpr static char16_t high[32] = {
		0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
		0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
	};
	auto out = String {};
	out.reserve(bytes_.size());
	for (const auto raw : bytes_) {
		const auto b = static_cast<unsigned char>(raw);
		appendUtf8(out, (b >= 0x80u && b <= 0x9Fu) ? static_cast<u32>(high[b - 0x80u]) : static_cast<u32>(b));
	}
	return Utf8String(out.begin(), out.end());
}

#if defined(_WIN32)
Opt<Utf8String> hg::toUtf8(ref<const std::filesystem::path> path_) {
	const auto& wide = path_.native();
	if (wide.empty()) {
		return SomeVal<Utf8String>(Utf8String {});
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
		reinterpret_cast<ptr<char>>(result.data()), size, nullptr, nullptr
	);
	if (written != size) {
		return None;
	}

	std::ranges::replace(result, u8'\\', u8'/');
	return SomeVal<Utf8String>(::hg::move(result));
}

Opt<std::filesystem::path> hg::pathFromUtf8(const Utf8StringView text_) {
	if (text_.empty()) {
		return SomeVal<std::filesystem::path>(std::filesystem::path {});
	}

	if (text_.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return None;
	}

	const auto size = ::MultiByteToWideChar(
		CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<ptr<const char>>(text_.data()), static_cast<int>(text_.size()), nullptr, 0
	);
	if (size <= 0) {
		return None;
	}

	auto wide = std::wstring(static_cast<std::size_t>(size), L'\0');
	const auto written = ::MultiByteToWideChar(
		CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<ptr<const char>>(text_.data()), static_cast<int>(text_.size()),
		wide.data(), size
	);
	if (written != size) {
		return None;
	}

	return SomeVal<std::filesystem::path>(std::filesystem::path { ::hg::move(wide) });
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

	return SomeVal<std::filesystem::path>(std::filesystem::path { bytes });
}
#endif

u32 hg::decodeUtf8(const StringView bytes_, ref<String::size_type> offset_) noexcept {
	if (offset_ >= bytes_.size()) {
		return utf8Replacement;
	}

	auto codePoint = u32 {};
	const auto length = decodeSequence(bytes_, offset_, codePoint);
	if (length == 0uLL) {
		++offset_;
		return utf8Replacement;
	}

	offset_ += length;
	return codePoint;
}

String::size_type hg::nextUtf8Boundary(const StringView bytes_, const String::size_type offset_) noexcept {
	if (offset_ >= bytes_.size()) {
		return bytes_.size();
	}

	auto next = offset_;
	std::ignore = decodeUtf8(bytes_, next);
	return next;
}

String::size_type hg::prevUtf8Boundary(const StringView bytes_, const String::size_type offset_) noexcept {
	const auto end = std::min(offset_, bytes_.size());
	if (end == 0uLL) {
		return 0uLL;
	}

	// A sequence of two or more bytes starts with a lead byte, which is always a unit start.
	for (auto length = std::min(String::size_type { 4uLL }, end); length > 1uLL; --length) {
		auto codePoint = u32 {};
		if (decodeSequence(bytes_, end - length, codePoint) >= length) {
			return end - length;
		}
	}

	return end - 1uLL;
}

void hg::appendUtf8(ref<String> out_, const u32 codePoint_) {
	const auto surrogate = codePoint_ >= 0xD800u && codePoint_ <= 0xDFFFu;
	const auto cp = (surrogate || codePoint_ > 0x10FFFFu) ? utf8Replacement : codePoint_;
	if (cp < 0x80u) {
		out_.push_back(static_cast<char>(cp));

	} else if (cp < 0x800u) {
		out_.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
		out_.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));

	} else if (cp < 0x10000u) {
		out_.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
		out_.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
		out_.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));

	} else {
		out_.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
		out_.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
		out_.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
		out_.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
	}
}

/**/

namespace {
	/** Byte-level UTF-8 decoding: rejects overlongs, surrogates, > U+10FFFF, truncation. */
	String::size_type decodeSequence(const StringView bytes_, const String::size_type offset_, ref<u32> codePoint_) noexcept {
		const auto b = static_cast<unsigned char>(bytes_[offset_]);
		auto len = String::size_type {};
		auto cp = u32 {};

		if (b < 0x80u) {
			codePoint_ = b;
			return 1uLL;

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
			return 0uLL;
		}

		if (len > bytes_.size() - offset_) {
			return 0uLL;
		}

		for (auto k = String::size_type { 1uLL }; k < len; ++k) {
			const auto c = bytes_[offset_ + k];
			if (not isContinuationByte(c)) {
				return 0uLL;
			}

			cp = (cp << 6u) | (static_cast<unsigned char>(c) & 0x3Fu);
		}

		if ((len == 3uLL && cp < 0x800u) || (len == 4uLL && cp < 0x10000u) || cp > 0x10FFFFu ||
			(cp >= 0xD800u && cp <= 0xDFFFu)) {
			return 0uLL;
		}

		codePoint_ = cp;
		return len;
	}

	bool isValidUtf8(const StringView bytes_) noexcept {
		auto offset = String::size_type {};
		while (offset < bytes_.size()) {
			auto codePoint = u32 {};
			const auto length = decodeSequence(bytes_, offset, codePoint);
			if (length == 0uLL) {
				return false;
			}

			offset += length;
		}

		return true;
	}

	bool isContinuationByte(const char byte_) noexcept {
		return (static_cast<unsigned char>(byte_) & 0xC0u) == 0x80u;
	}
}
