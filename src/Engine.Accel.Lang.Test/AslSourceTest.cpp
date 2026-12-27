#include "pch.h"

/**/

import Engine.Accel.Lang;
import Engine.Common;
import std;

using namespace hg::engine::accel::lang;
using namespace hg;

// plain text must not pass as ASL by accident
static_assert(not std::is_convertible_v<StringView, AslSource>);
static_assert(not std::is_convertible_v<const char*, AslSource>);
// a temporary String would dangle
static_assert(not std::is_constructible_v<AslSource, String>);
static_assert(not std::is_constructible_v<AslSource, const String>);
static_assert(std::is_constructible_v<AslSource, String&>);
static_assert(not std::is_convertible_v<String&, AslSource>);

namespace hg::test {
	TEST(AslSource, LiteralKeepsTheText) {
		EXPECT_EQ("fn main() {}"_asl.text(), StringView { "fn main() {}" });
	}
}
