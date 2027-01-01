#include "pch.h"

/**/

#include <clocale>

/**/

#include <Engine.Common/String/FindIgnoringCase.hpp>

import Engine.Common;

using namespace hg;

namespace hg::test {
	constexpr static auto notFound = static_cast<std::size_t>(-1);

	TEST(FindIgnoringCase, FindsAtStartMiddleAndEnd) {
		EXPECT_EQ(findIgnoringCase("Point Light", "poi").value_or(notFound), 0uz);
		EXPECT_EQ(findIgnoringCase("Point Light", "T L").value_or(notFound), 4uz);
		EXPECT_EQ(findIgnoringCase("Point Light", "GHT").value_or(notFound), 8uz);
	}

	TEST(FindIgnoringCase, FindsTheNextFromAnOffset) {
		EXPECT_EQ(findIgnoringCase("aXax", "AX").value_or(notFound), 0uz);
		EXPECT_EQ(findIgnoringCase("aXax", "AX", 1uz).value_or(notFound), 2uz);
		EXPECT_FALSE(findIgnoringCase("aXax", "AX", 3uz).has_value());
	}

	TEST(FindIgnoringCase, EmptyPartIsFoundAtTheOffset) {
		EXPECT_EQ(findIgnoringCase("abc", "", 2uz).value_or(notFound), 2uz);
		EXPECT_EQ(findIgnoringCase("abc", "", 3uz).value_or(notFound), 3uz);
		EXPECT_EQ(findIgnoringCase("", "").value_or(notFound), 0uz);
		EXPECT_FALSE(findIgnoringCase("abc", "", 4uz).has_value());
	}

	TEST(FindIgnoringCase, LongerPartIsNotFound) {
		EXPECT_EQ(findIgnoringCase("abc", "ABC").value_or(notFound), 0uz);
		EXPECT_FALSE(findIgnoringCase("abc", "abcd").has_value());
	}

	TEST(FindIgnoringCase, LeavesOtherBytesAlone) {
		EXPECT_EQ(findIgnoringCase("90\u00B0", "\u00B0").value_or(notFound), 2uz);
		EXPECT_FALSE(findIgnoringCase("\u00E4", "\u00C4").has_value());
	}

	TEST(FindIgnoringCase, ByteAbove127IsComparedAsItIs) {

		const auto previous = std::string { std::setlocale(LC_CTYPE, nullptr) };
		ASSERT_NE(std::setlocale(LC_CTYPE, ".1252"), nullptr);
		const auto found = findIgnoringCase("\xE4", "\xC4").has_value();
		std::setlocale(LC_CTYPE, previous.c_str());

		EXPECT_FALSE(found);
	}
}
