#include "pch.h"

/**/

import Engine.Common;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace hg::test {
	TEST(LintReport, TheCountsFollowTheOrderOfTheRules) {
		const Array findings {
			FileFinding { "a.cpp", Finding { "cref", 1, 1, "m", {} } },
			FileFinding { "a.cpp", Finding { "trailing-whitespace", 2, 1, "m", {} } },
			FileFinding { "b.cpp", Finding { "trailing-whitespace", 1, 1, "m", {} } }
		};

		EXPECT_EQ(toCountsLine(findings), "3 findings: trailing-whitespace 2, cref 1\n");
	}

	TEST(LintReport, JsonIsEscapedAndAnEmptyArrayWhenClean) {
		const Array findings {
			FileFinding { "a\"b.cpp", Finding { "cref", 2, 3, "tab\there \\", {} } }
		};

		EXPECT_EQ(toJson({}), "[]\n");
		EXPECT_EQ(
			toJson(findings),
			"[\n{\"path\":\"a\\\"b.cpp\",\"line\":2,\"column\":3,\"rule\":\"cref\",\"message\":\"tab\\u0009here \\\\\",\"fixable\":false}\n]\n"
		);
		EXPECT_EQ(toText(findings), "a\"b.cpp:2:3: cref: tab\there \\\n");
		EXPECT_EQ(toCountsLine(findings), "1 findings: cref 1\n");
		EXPECT_EQ(toCountsLine({}), "0 findings\n");
	}
}
