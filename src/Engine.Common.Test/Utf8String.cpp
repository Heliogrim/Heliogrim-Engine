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
