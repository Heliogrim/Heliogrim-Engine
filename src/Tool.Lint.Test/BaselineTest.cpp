#include "pch.h"

/**/

#include <format>

import Engine.Common;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	[[nodiscard]] FileFinding findingOf(const StringView path_, const StringView rule_, const StringView text_ = "a;");
}

namespace hg::test {
	TEST(LintBaseline, CountsAreWrittenSortedByPathRuleAndText) {
		const Array findings {
			findingOf("b.cpp", "cref"),
			findingOf("a.cpp", "raw-pointer"),
			findingOf("a.cpp", "cref", "b;\tc;"),
			findingOf("a.cpp", "cref"),
			findingOf("b.cpp", "cref")
		};

		const auto text = toBaselineText(findings);

		EXPECT_EQ(text, "1\tcref\ta.cpp\ta;\n1\tcref\ta.cpp\tb;\tc;\n1\traw-pointer\ta.cpp\ta;\n2\tcref\tb.cpp\ta;\n");
		ASSERT_EQ(parseBaseline(text).entries.size(), 4uz);
		EXPECT_EQ(parseBaseline(text).entries[1].text, "b;\tc;");
		EXPECT_TRUE(parseBaseline(text).failures.empty());
	}

	TEST(LintBaseline, EveryMalformedLineIsAFailure) {
		const auto baseline = parseBaseline(
			"1\tcref\ta.cpp\ta;\r\n\nx\tcref\tb.cpp\ta;\n1\tcref\n1\tcref\td.cpp\n-1\tcref\tc.cpp\ta;\n2\tcref\ta.cpp\ta;\n"
		);

		EXPECT_EQ(baseline.entries.size(), 1uz);
		EXPECT_EQ(baseline.failures.size(), 5uz);
	}

	TEST(LintBaseline, UnknownRulesAndPathsWhichAreNeverWrittenAreMalformed) {
		for (const auto line : {
			"1\tno-such-rule\ta.cpp",
			"1\tcref\t\xFF.cpp",
			"1\tcref\t/a.cpp",
			"1\tcref\tC:/a.cpp",
			"1\tcref\tsrc\\a.cpp",
			"1\tcref\t./a.cpp",
			"1\tcref\tsrc/../a.cpp",
			"1\tcref\t../a.cpp",
			"1\tcref\tsrc//a.cpp"
		}) {
			const auto baseline = parseBaseline(std::format("\n{}\ta;\n", line));

			EXPECT_TRUE(baseline.entries.empty()) << line;
			ASSERT_EQ(baseline.failures.size(), 1uz) << line;
			EXPECT_NE(baseline.failures[0].message().find("line 2"), String::npos) << line;
		}
	}

	TEST(LintBaseline, OnlyCopiesAboveTheirCountAreReported) {
		const auto baseline = parseBaseline("1\tcref\ta.cpp\ta;\n1\tcref\tb.cpp\ta;\n");
		const Array<String, 2uz> checked { "a.cpp", "b.cpp" };

		const auto comparison = compareBaseline(
			baseline,
			checked,
			{ findingOf("a.cpp", "cref"), findingOf("b.cpp", "cref"), findingOf("b.cpp", "cref") },
			false
		);

		ASSERT_EQ(comparison.findings.size(), 2uz);
		EXPECT_EQ(comparison.findings[0].path, "b.cpp");
		EXPECT_EQ(comparison.findings[0].finding.message, "m (2 such lines found, 1 allowed)");
		EXPECT_FALSE(comparison.tightenable);
	}

	TEST(LintBaseline, OnlyTheNewLineIsReported) {
		const auto baseline = parseBaseline("1\tcref\ta.cpp\tknown;\n");
		const Array<String, 1uz> checked { "a.cpp" };

		// above the known one, and in place of it
		const auto added = compareBaseline(
			baseline,
			checked,
			{ findingOf("a.cpp", "cref", "added;"), findingOf("a.cpp", "cref", "known;") },
			false
		);
		ASSERT_EQ(added.findings.size(), 1uz);
		EXPECT_EQ(added.findings[0].text, "added;");
		EXPECT_EQ(added.findings[0].finding.message, "m");

		const auto swapped = compareBaseline(baseline, checked, { findingOf("a.cpp", "cref", "added;") }, false);
		EXPECT_EQ(swapped.findings.size(), 1uz);
		EXPECT_TRUE(swapped.tightenable);

		// known for another rule or in another file only
		EXPECT_EQ(compareBaseline(baseline, checked, { findingOf("a.cpp", "cassert", "known;") }, false).findings.size(), 1uz);
		EXPECT_EQ(compareBaseline(baseline, checked, { findingOf("b.cpp", "cref", "known;") }, false).findings.size(), 1uz);
	}

	TEST(LintBaseline, OnlyACheckedFileCanTightenTheBaseline) {
		const auto baseline = parseBaseline("1\tcref\ta.cpp\ta;\n");
		const Array<String, 1uz> checked { "a.cpp" };

		EXPECT_TRUE(compareBaseline(baseline, checked, {}, false).tightenable);
		EXPECT_FALSE(compareBaseline(baseline, {}, {}, false).tightenable);
	}

	TEST(LintBaseline, ARuleWhichDidNotRunCannotTighten) {
		const auto baseline = parseBaseline("1\tconst-parameter\ta.cpp\ta;\n");
		const Array<String, 1uz> checked { "a.cpp" };

		EXPECT_FALSE(compareBaseline(baseline, checked, {}, false).tightenable);
		EXPECT_TRUE(compareBaseline(baseline, checked, {}, true).tightenable);
	}
}

/**/

namespace {
	FileFinding findingOf(const StringView path_, const StringView rule_, const StringView text_) {
		return FileFinding { String { path_ }, Finding { rule_, 1, 1, "m", {} }, String { text_ } };
	}
}
