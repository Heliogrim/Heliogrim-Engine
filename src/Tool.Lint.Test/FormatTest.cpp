#include "pch.h"

/**/

#include <format>
#include <utility>

import Engine.Common;
import Engine.Diagnostics;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] Source parse(const StringView text_);

		[[nodiscard]] String formatted(const StringView text_);

		/* formats once to expected_, which a second run keeps */
		void expectFormat(const StringView text_, const StringView expected_);

		[[nodiscard]] bool isSame(const StringView before_, const StringView after_);
	}

	TEST(LintFormat, EveryFixAlone) {
		expectFormat("int a = 0; \t\n", "int a = 0;\n");
		expectFormat("int a = 0;", "int a = 0;\n");
		expectFormat("static constexpr inline int a = 0;\n", "inline constexpr static int a = 0;\n");
		expectFormat(
			"void f() {\n\tif (a) {\n\t\treturn;\n\t}\n\tg();\n}\n",
			"void f() {\n\tif (a) {\n\t\treturn;\n\t}\n\n\tg();\n}\n"
		);
		expectFormat(
			"void f() {\n\tif (a) {\n\t\tg();\n\t} else {\n\t\th();\n\t}\n}\n",
			"void f() {\n\tif (a) {\n\t\tg();\n\n\t} else {\n\t\th();\n\t}\n}\n"
		);
	}

	TEST(LintFormat, EveryFixTogether) {
		expectFormat(
			"static constexpr int a = 0; \nvoid f() {\n\tif (a) {\n\t\tg(); \n\t} else {\n\t\th();\n\t}\n"
			"\tif (a) return; \n\tg();\n} ",
			"constexpr static int a = 0;\nvoid f() {\n\tif (a) {\n\t\tg();\n\n\t} else {\n\t\th();\n\t}\n"
			"\tif (a) return;\n\n\tg();\n}\n"
		);
		// a last line of blanks without its end
		expectFormat("int a;\n  ", "int a;\n");
		for (const auto text : { "int a;\r\n\r", "int a;\r\n  \r", "int a;\r\n\r\r" }) {
			expectFormat(text, "int a;\r\n");
		}
	}

	TEST(LintFormat, AnAllowedFindingStaysAsWritten) {
		expectFormat(
			"import C;\nimport B; // NOLINT(include-order): c first\nimport A;\n\nstatic constexpr int a = 1; \n",
			"import C;\nimport B; // NOLINT(include-order): c first\nimport A;\n\nconstexpr static int a = 1;\n"
		);
		expectFormat(
			"static constexpr int a = 1; // NOLINT(specifier-order): kept\n",
			"static constexpr int a = 1; // NOLINT(specifier-order): kept\n"
		);
	}

	TEST(LintFormat, ACommentStaysAboveTheLineWhichItAllows) {
		constexpr auto includes = "// NOLINT(cassert): r\n#include <cassert>\n#include <algorithm>\n#include \"Engine.A/a.hpp\"\n";
		expectFormat(includes, includes);
		expectFormat(
			"// NOLINT(cassert): r\n#include <cassert>\n#include \"Engine.A/b.hpp\"\n#include \"Engine.A/a.hpp\"\n",
			"// NOLINT(cassert): r\n#include <cassert>\n\n#include \"Engine.A/a.hpp\"\n#include \"Engine.A/b.hpp\"\n"
		);

		constexpr auto spaced =
			"{\n\tif (a) {\n\t\tg();\n\n\t// NOLINT(void-pointer): r\n\t} else if (void* p = g()) {\n\t\th();\n\t}\n}\n";
		expectFormat(
			"{\n\tif (a) {\n\t\tg();\n\t// NOLINT(void-pointer): r\n\t} else if (void* p = g()) {\n\t\th();\n\t}\n}\n",
			spaced
		);
		expectFormat(spaced, spaced);
	}

	TEST(LintFormat, ChangesShowEveryRemovedLine) {
		constexpr auto noEnd = "\\ no newline at end of file\n";

		EXPECT_EQ(toChanges("a", "int a;\n   ", "int a;\n"), std::format("a:2\n-   \n{}", noEnd));
		EXPECT_EQ(toChanges("a", "  ", ""), std::format("a:1\n-  \n{}", noEnd));
		EXPECT_EQ(toChanges("a", "int a;\n\t\n\t", "int a;\n\n"), std::format("a:2\n-\t\n+\na:3\n-\t\n{}", noEnd));
		// a blank line which replaces a blank line is a change of it, not an insertion
		EXPECT_EQ(toChanges("a", "a;\n \nb;\n", "a;\n\nb;\n"), "a:2\n- \n+\n");
		EXPECT_EQ(toChanges("a", "a;\nb;\n", "a;\n\nb;\n"), "a:2\n+\n");
		// a line which moved, and lines which go in the middle
		EXPECT_EQ(toChanges("a", "c;\na;\nb;\nd;\n", "a;\nb;\nc;\nd;\n"), "a:1\n-c;\na:4\n+c;\n");
		EXPECT_EQ(toChanges("a", "a;\nb;\nc;\nd;\n", "a;\nd;\n"), "a:2\n-b;\na:3\n-c;\n");
	}

	TEST(LintFormat, ChangesOfAHugeMiddleAreRemovedThenAdded) {
		auto middle = String {};
		for (auto i = 0; i < 5'000; ++i) {
			middle += "x;\n";
		}

		const auto changes = toChanges("a", "a;\n" + middle + "b;\n", "c;\n" + middle + "d;\n");

		EXPECT_TRUE(changes.starts_with("a:1\n-a;\na:2\n-x;\n"));
		EXPECT_NE(changes.find("-b;\na:5003\n+c;\na:5003\n+x;\n"), String::npos);
		EXPECT_TRUE(changes.ends_with("+x;\na:5003\n+d;\n"));
	}

	TEST(LintFormat, LineEndsAndTheByteOrderMarkSurvive) {
		expectFormat(
			"void f() { \r\n\tif (a) return;\r\n\tg();\r\n}",
			"void f() {\r\n\tif (a) return;\r\n\r\n\tg();\r\n}\r\n"
		);
		expectFormat("int a; \nint b; \n", "int a;\nint b;\n");
		expectFormat("int a; \r\nint b; \nint c; \r\n", "int a;\r\nint b;\nint c;\r\n");
		expectFormat("\xEF\xBB\xBF" "int a; ", "\xEF\xBB\xBF" "int a;\n");
		expectFormat("", "");
	}

	TEST(LintFormat, BlanksInBlockCommentsGoAndRawStringsStay) {
		expectFormat("/* a  \n * b\t\r\n */\nint a;\n", "/* a\n * b\r\n */\nint a;\n");
		expectFormat(
			"auto s = R\"(static constexpr  \n\tif (a) return;  \n\tg();)\"; \n",
			"auto s = R\"(static constexpr  \n\tif (a) return;  \n\tg();)\";\n"
		);
	}

	TEST(LintFormat, SpecifiersAroundACommentStay) {
		constexpr auto text = StringView { "static constexpr /* c */ inline int a = 0;\n" };
		expectFormat(text, text);
	}

	TEST(LintFormat, AGuardInsideAConditionalGetsNoFixInADirective) {
		constexpr auto closed = StringView { "void f() {\n#ifdef A\n\tif (a) return;\n#endif\n\tg();\n}\n" };
		expectFormat(closed, closed);
		expectFormat(
			"void f() {\n#ifdef A\n\tif (a) return;\n\tg();\n#endif\n}\n",
			"void f() {\n#ifdef A\n\tif (a) return;\n\n\tg();\n#endif\n}\n"
		);
	}

	TEST(LintFormat, TheTokenCheckRefusesAWrongEdit) {
		EXPECT_FALSE(isSame("int a;\n", "int b;\n"));
		EXPECT_FALSE(isSame("int a;\n", "inta;\n"));
		EXPECT_FALSE(isSame("int a; // c\n", "int a;\n"));
		EXPECT_FALSE(isSame("static const int a;\n", "const static int a;\n"));
		EXPECT_FALSE(isSame("static constexpr int a;\n", "static int a;\n"));
		EXPECT_FALSE(isSame("auto s = R\"(a \nb)\";\n", "auto s = R\"(a\nb)\";\n"));
		EXPECT_FALSE(isSame("/* a\nb */\n", "/* ab */\n"));

		EXPECT_TRUE(isSame("static constexpr inline int a;\n", "inline constexpr static int a;\n"));
		EXPECT_TRUE(isSame("/* a \r\nb */ int a;", "/* a\r\nb */\nint a;\n"));
	}

	/**/

	namespace {
		Source parse(const StringView text_) {
			auto source = Source::parse(String { "a.cpp" }, String { text_ });
			if (not source.has_value()) {
				ADD_FAILURE() << "does not lex: " << text_;
				return std::move(*Source::parse(String { "a.cpp" }, String {}));
			}

			return std::move(*source);
		}

		String formatted(const StringView text_) {
			auto result = format(parse(text_));
			if (not result.has_value()) {
				ADD_FAILURE() << "refused: " << text_;
				return {};
			}

			return std::move(*result);
		}

		void expectFormat(const StringView text_, const StringView expected_) {
			EXPECT_EQ(formatted(text_), expected_);
			EXPECT_EQ(formatted(expected_), expected_);
		}

		bool isSame(const StringView before_, const StringView after_) {
			return haveSameTokens(parse(before_), parse(after_));
		}
	}
}
