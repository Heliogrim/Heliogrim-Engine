#include "pch.h"

/**/

#include <Engine.Common/String/Trim.hpp>

import Engine.Common;

using namespace hg;

namespace hg::test {
	TEST(Trim, CutsBothEndsOnly) {
		EXPECT_EQ(trimmed(" \t a \tb\t "), "a \tb");
		EXPECT_EQ(trimmed("a"), "a");
	}

	TEST(Trim, NothingButTheSetIsEmpty) {
		EXPECT_EQ(trimmed(""), "");
		EXPECT_EQ(trimmed("  "), "");
		EXPECT_EQ(trimmed(" \t "), "");
	}

	TEST(Trim, KeepsWhatIsNotInTheSet) {
		EXPECT_EQ(trimmed(" \ta\t ", " "), "\ta\t");
	}
}
