#include "pch.h"

/**/

#include <Engine.Common/String/Text.hpp>
#include <Engine.Common/String/Utf8String.hpp>

import Engine.Common;

using namespace hg;

namespace hg::test {
	static_assert(std::is_same_v<Text, Utf8String> && std::is_same_v<TextView, Utf8StringView>);

	// `Opt == Opt` is ambiguous for these payloads in tl::optional, so compare the unwrapped values.
	static void expectUtf8(const Opt<Utf8String>& actual_, const Utf8StringView expected_) {
		ASSERT_TRUE(actual_.has_value());
		EXPECT_EQ(*actual_, Utf8String { expected_ });
	}

	TEST(Utf8String, PathRoundTripKeepsNonAsciiNames) {
		const auto path = pathFromUtf8(u8"\u65E5\u672C/a.pkg");
		ASSERT_TRUE(path.has_value());
		EXPECT_EQ(*path, std::filesystem::path { u8"\u65E5\u672C/a.pkg" });
		expectUtf8(toUtf8(*path), u8"\u65E5\u672C/a.pkg");
	}

	TEST(Utf8String, Cp1252DecodesToUtf8) {
		EXPECT_EQ(fromCp1252("caf\xE9 \x80"), Utf8String { u8"caf\u00E9 \u20AC" });
		EXPECT_EQ(fromCp1252("\x81"), Utf8String { u8"\u0081" });
	}

	TEST(Utf8String, EmptyStaysEmpty) {
		expectUtf8(toUtf8({}), u8"");
		const auto empty = pathFromUtf8(u8"");
		ASSERT_TRUE(empty.has_value());
		EXPECT_TRUE(empty->empty());
	}

	TEST(Utf8String, ByteStringRoundTrip) {
		EXPECT_EQ(toByteString(u8"\u65E5"), "\xE6\x97\xA5");
		expectUtf8(fromByteString("\xE6\x97\xA5"), u8"\u65E5");
	}

	TEST(Utf8String, InvalidUtf8IsNone) {
		EXPECT_FALSE(fromByteString("a\xFF" "b").has_value());
		EXPECT_FALSE(fromByteString("caf\xE9").has_value());
		EXPECT_FALSE(pathFromUtf8(Utf8String { u8'a', static_cast<char8_t>(0xFF), u8'b' }).has_value());
	}

	TEST(Utf8String, MalformedSequencesAreNone) {
		EXPECT_FALSE(fromByteString("\xC0\x80").has_value());
		EXPECT_FALSE(fromByteString("\xE0\x80\x80").has_value());
		EXPECT_FALSE(fromByteString("\xED\xA0\x80").has_value());
		EXPECT_FALSE(fromByteString("\xF4\x90\x80\x80").has_value());
	}

	TEST(Utf8Decode, DecodesAsciiAndMultibyte) {
		const auto cases = std::array {
			std::pair { StringView { "a" }, 0x61u },
			std::pair { StringView { "\xC3\xA4" }, 0xE4u },
			std::pair { StringView { "\xE2\x82\xAC" }, 0x20ACu },
			std::pair { StringView { "\xF0\x9F\x98\x80" }, 0x1F600u }
		};
		for (const auto& [bytes, expected] : cases) {
			auto offset = String::size_type {};
			EXPECT_EQ(decodeUtf8(bytes, offset), expected);
			EXPECT_EQ(offset, bytes.size());
		}
	}

	TEST(Utf8Decode, InvalidAndTruncatedYieldReplacement) {
		for (const auto bytes : { StringView { "\xC3" }, StringView { "\x80" } }) {
			auto offset = String::size_type {};
			EXPECT_EQ(decodeUtf8(bytes, offset), utf8Replacement);
			EXPECT_EQ(offset, 1uLL);
			EXPECT_EQ(decodeUtf8(bytes, offset), utf8Replacement);
			EXPECT_EQ(offset, bytes.size());
		}
	}

	TEST(Utf8Decode, BoundariesSkipContinuationBytes) {
		const auto bytes = StringView { "a\xC3\xA4" "b" };
		EXPECT_EQ(nextUtf8Boundary(bytes, 1uLL), 3uLL);
		EXPECT_EQ(prevUtf8Boundary(bytes, 3uLL), 1uLL);
		EXPECT_EQ(prevUtf8Boundary(bytes, 0uLL), 0uLL);
		EXPECT_EQ(nextUtf8Boundary(bytes, bytes.size()), bytes.size());
	}

	TEST(Utf8Decode, BoundariesMatchDecodeStepsOnMalformedInput) {
		const auto cases = std::array {
			std::pair { StringView { "\xE2\x82" "a" }, std::vector<String::size_type> { 0uLL, 1uLL, 2uLL, 3uLL } },
			std::pair { StringView { "\xC3\xA4\x80" }, std::vector<String::size_type> { 0uLL, 2uLL, 3uLL } }
		};
		for (const auto& [bytes, boundaries] : cases) {
			for (auto i = std::size_t { 1uLL }; i < boundaries.size(); ++i) {
				auto offset = boundaries[i - 1uLL];
				std::ignore = decodeUtf8(bytes, offset);

				EXPECT_EQ(offset, boundaries[i]);
				EXPECT_EQ(nextUtf8Boundary(bytes, boundaries[i - 1uLL]), boundaries[i]);
				EXPECT_EQ(prevUtf8Boundary(bytes, boundaries[i]), boundaries[i - 1uLL]);
			}
		}
	}

	TEST(Utf8Decode, AppendReplacesInvalidCodePoints) {
		for (const auto codePoint : { 0xD800u, 0x110000u }) {
			auto bytes = String {};
			appendUtf8(bytes, codePoint);
			EXPECT_EQ(bytes, "\xEF\xBF\xBD");
		}
	}

	TEST(Utf8Decode, AppendRoundTrips) {
		for (const auto codePoint : { 0x61u, 0xE4u, 0x20ACu, 0x1F600u }) {
			auto bytes = String {};
			appendUtf8(bytes, codePoint);

			auto offset = String::size_type {};
			EXPECT_EQ(decodeUtf8(bytes, offset), codePoint);
			EXPECT_EQ(offset, bytes.size());
		}
	}

	#ifdef WIN32
	TEST(Utf8String, ToUtf8UsesGenericSeparators) {
		expectUtf8(toUtf8(std::filesystem::path { L"a\\b" }), u8"a/b");
	}

	TEST(Utf8String, LoneSurrogateIsNone) {
		const auto path = std::filesystem::path { std::wstring { L'a', static_cast<wchar_t>(0xD800), L'b' } };
		EXPECT_NO_THROW(std::ignore = toUtf8(path));
		EXPECT_FALSE(toUtf8(path).has_value());
	}
	#endif
}
