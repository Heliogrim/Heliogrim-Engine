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
		[[nodiscard]] Source parse(const StringView text_, const StringView path_);

		[[nodiscard]] String formatted(const StringView text_, const StringView path_);

		/* formats once to expected_, which a second run keeps */
		void expectFormat(const StringView path_, const StringView text_, const StringView expected_);

		void expectKept(const StringView path_, const StringView text_);

		[[nodiscard]] bool isSame(const StringView before_, const StringView after_, const StringView path_ = "a.cpp");

		[[nodiscard]] Vector<Finding> findings(const StringView text_, const StringView path_);
	}

	TEST(LintIncludes, HeaderGroupsAndGuardedImports) {
		expectFormat(
			"X/SceneBase.hpp",
			"#pragma once\n#include \"B.hpp\"\n#include <Engine.Reflect/Inherit/InheritBase.hpp>\n#include \"../A.hpp\"\n"
			"#include <Engine.Common/__macro.hpp>\n#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport std;\n#endif\n"
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport Engine.Common;\n#endif\n\nnamespace hg {}\n",
			"#pragma once\n#include <Engine.Common/__macro.hpp>\n#include <Engine.Reflect/Inherit/InheritBase.hpp>\n\n"
			"#include \"B.hpp\"\n#include \"../A.hpp\"\n\n"
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport Engine.Common;\nimport std;\n#endif\n\nnamespace hg {}\n"
		);
	}

	TEST(LintIncludes, SegmentSort) {
		expectFormat(
			"X/A.hpp",
			"#pragma once\n#include <Engine.Assets.Type/Asset.hpp>\n#include <Engine.Assets/Assets.hpp>\n"
			"#include <Engine.Assets/AssetTypeId.hpp>\n#include <Editor.Action/Action/Import/AutoImportAction.hpp>\n"
			"#include <Editor.Action/ActionManager.hpp>\n#include <Engine.Common/__macro.hpp>\n"
			"#include <Engine.Common/Sal.hpp>\n#include <cstdlib>\n#include <Engine.Assets.Type/AssetConcept.hpp>\n",
			"#pragma once\n#include <cstdlib>\n#include <Editor.Action/ActionManager.hpp>\n"
			"#include <Editor.Action/Action/Import/AutoImportAction.hpp>\n#include <Engine.Assets/Assets.hpp>\n"
			"#include <Engine.Assets/AssetTypeId.hpp>\n#include <Engine.Assets.Type/Asset.hpp>\n"
			"#include <Engine.Assets.Type/AssetConcept.hpp>\n#include <Engine.Common/__macro.hpp>\n"
			"#include <Engine.Common/Sal.hpp>\n"
		);
	}

	TEST(LintIncludes, MainFirstAndAVendorBarrier) {
		expectFormat(
			"X/Engine.cpp",
			"#include <Engine.Logging/Logger.hpp>\n#include \"Engine.hpp\"\n#include <spdlog/spdlog.h>\n"
			"#include \"EngineState.hpp\"\nimport std;\n\nusing namespace hg;\n",
			"#include <spdlog/spdlog.h>\n\n/**/\n\n#include \"Engine.hpp\"\n\n#include <Engine.Logging/Logger.hpp>\n\n"
			"#include \"EngineState.hpp\"\n\nimport std;\n\nusing namespace hg;\n"
		);
	}

	TEST(LintIncludes, PchThenABarrier) {
		expectFormat(
			"X/Test.cpp",
			"#include \"pch.h\"\n#include <Engine.B/B.hpp>\n#include <Engine.A/A.hpp>\nimport Engine.Common;\n",
			"#include \"pch.h\"\n\n/**/\n\n#include <Engine.A/A.hpp>\n#include <Engine.B/B.hpp>\n\nimport Engine.Common;\n"
		);
	}

	TEST(LintIncludes, BarriersKeepBlocksApart) {
		expectFormat(
			"X/K.cpp",
			"/* gli */\n#include <Engine.Common/GLMConfig.hpp>\n#include <gli/texture.hpp>\n#include <Engine.X/Y.hpp>\n\n"
			"/**/\n#include <Engine.B/B.hpp>\n#define FOO\n#include <Engine.A/A.hpp>\n",
			"/* gli */\n#include <Engine.Common/GLMConfig.hpp>\n\n#include <gli/texture.hpp>\n\n/**/\n\n"
			"#include <Engine.X/Y.hpp>\n\n/**/\n#include <Engine.B/B.hpp>\n#define FOO\n#include <Engine.A/A.hpp>\n"
		);
	}

	TEST(LintIncludes, ConditionalIncludesStayAndDuplicatesGo) {
		expectFormat(
			"X/Foo.Structured.cpp",
			"#include \"Foo.hpp\"\n#include \"Foo.hpp\"\n#ifdef _WIN32\n#include <b.h>\n#include <a.h>\n#endif\nimport std;\n",
			"#include \"Foo.hpp\"\n#ifdef _WIN32\n#include <b.h>\n#include <a.h>\n#endif\n\nimport std;\n"
		);
	}

	TEST(LintIncludes, APinnedSystemBlockKeepsTheMainHeader) {
		expectFormat(
			"X/Input.cpp",
			"#include <SDL3.hpp>\n\n/**/\n\n#include \"B.hpp\"\n#include \"Input.hpp\"\n",
			"#include <SDL3.hpp>\n\n/**/\n\n#include \"Input.hpp\"\n\n#include \"B.hpp\"\n"
		);
	}

	TEST(LintIncludes, PartitionsOfAModuleUnitFormAGroup) {
		expectFormat(
			"X/Part.ccm",
			"module;\n\nexport module A:Part;\n\nimport :B;\nimport std;\nimport Engine.Common;\nimport :A;\n",
			"module;\n\nexport module A:Part;\n\nimport Engine.Common;\nimport std;\n\nimport :A;\nimport :B;\n"
		);
	}

	TEST(LintIncludes, AThirdPartyBlockStays) {
		expectKept("X/__tinyexr.cpp", "#define TINYEXR_IMPLEMENTATION\n#include <zlib/zlib.h>\n#include <tinyexr/tinyexr.h>\n");
	}

	TEST(LintIncludes, AnIncludeGuardIsTopLevel) {
		expectFormat(
			"X/Foo.hpp",
			"#ifndef FOO_HPP\n#define FOO_HPP\n#include \"b.hpp\"\n#include <Engine.A/A.hpp>\n#endif\n",
			"#ifndef FOO_HPP\n#define FOO_HPP\n#include <Engine.A/A.hpp>\n\n#include \"b.hpp\"\n#endif\n"
		);
	}

	TEST(LintIncludes, LineEndsAndTheByteOrderMarkStay) {
		expectFormat(
			"X/T.cpp",
			"\xEF\xBB\xBF" "#include \"pch.h\"\r\n#include <Engine.B/B.hpp>\r\n#include <Engine.A/A.hpp>\r\n",
			"\xEF\xBB\xBF" "#include \"pch.h\"\r\n\r\n/**/\r\n\r\n#include <Engine.A/A.hpp>\r\n#include <Engine.B/B.hpp>\r\n"
		);
		// a file of only includes, without a line end
		expectFormat("x.cpp", "#include \"b.hpp\"\n#include \"a.hpp\"", "#include \"a.hpp\"\n#include \"b.hpp\"\n");
		expectFormat(
			"a.hpp",
			"int a;\r\nimport std;",
			"int a;\r\n#if not defined(HG_MODULE_INTERFACE_UNIT)\r\nimport std;\r\n#endif\r\n"
		);
	}

	TEST(LintIncludes, ABlockAfterAnEndifGetsABlankLine) {
		expectFormat(
			"a.cpp",
			"#ifdef A\n#endif\n#include \"a.hpp\"\n",
			"#ifdef A\n#endif\n\n#include \"a.hpp\"\n"
		);
	}

	TEST(LintIncludes, TextInACommentARawStringOrAConditionalIsNoInclude) {
		expectKept("a.cpp", "/*\n#include \"b.hpp\"\n#include \"a.hpp\"\n*/\n");
		expectKept("a.cpp", "auto s = R\"(\n#include \"b.hpp\"\n#include \"a.hpp\"\nimport b;\nimport a;\n)\";\n");
		expectKept("a.cpp", "#if 0\n#include \"b.hpp\"\n#include \"a.hpp\"\n#endif\n");
		expectKept("a.cpp", "#define A \\\nimport b; \\\nimport a;\n");
	}

	TEST(LintIncludes, ACommentOfALineMovesWithIt) {
		expectFormat(
			"x.cpp",
			"#include \"b.hpp\" // why b\n#include \"a.hpp\" /* a */\n",
			"#include \"a.hpp\" /* a */\n#include \"b.hpp\" // why b\n"
		);
	}

	TEST(LintIncludes, ABlockWhichWouldLoseOrBreakTextStays) {
		// a comment which goes on in the next line
		expectKept("a.cpp", "#include \"b.hpp\"\n#include \"a.hpp\" /*\n*/\n");
		// a dropped duplicate with another comment or export
		expectKept("a.cpp", "#include \"b.hpp\"\n#include \"a.hpp\"\n#include \"a.hpp\" // why\n");
		expectKept("a.ccm", "import b;\nimport a;\nexport import a;\n");
		// a comment on the `#endif` of the guard
		expectKept(
			"a.hpp",
			"#include \"b.hpp\"\n#include \"a.hpp\"\n#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport std;\n#endif // why\n"
		);
	}

	TEST(LintIncludes, OneFindingPerBlockAtItsFirstEntry) {
		const auto found = findings(
			"int a;\n\n\t#include \"b.hpp\"\n#include \"a.hpp\"\n#define A\n#include \"d.hpp\"\n#include \"c.hpp\"\n",
			"a.cpp"
		);

		ASSERT_EQ(found.size(), 2uz);
		EXPECT_EQ(found[0].rule, "include-order");
		EXPECT_EQ(found[0].line, 3u);
		EXPECT_EQ(found[0].column, 2u);
		EXPECT_EQ(found[1].line, 6u);
		EXPECT_TRUE(found[1].fix.has_value());
	}

	TEST(LintIncludes, TheTokenCheckAllowsTheSortedBlock) {
		EXPECT_TRUE(isSame(
			"#include \"pch.h\"\n#include \"b\"\n#include \"a\"\n#include \"a\"\nimport x;\n",
			"#include \"pch.h\"\n\n/**/\n\n#include \"a\"\n#include \"b\"\n\nimport x;\n"
		));
		EXPECT_TRUE(isSame(
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport b;\n#endif\nimport a;\n",
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport a;\nimport b;\n#endif\n",
			"a.hpp"
		));
		EXPECT_TRUE(isSame("#include \"a\"\n/**/\n#include \"a\"\n", "#include \"a\"\n/**/\n#include \"a\"\n"));
	}

	TEST(LintIncludes, TheTokenCheckRefusesAnythingElse) {
		// lost, added, another comment
		EXPECT_FALSE(isSame("#include \"a\"\n#include \"b\"\n", "#include \"a\"\n"));
		EXPECT_FALSE(isSame("#include \"a\"\n", "#include \"a\"\n#include \"b\"\n"));
		EXPECT_FALSE(isSame("#include \"a\"\n", "#include \"a\"\n#include \"a\"\n"));
		EXPECT_FALSE(isSame("#include \"a\" // a\n#include \"b\"\n", "#include \"a\"\n#include \"b\" // a\n"));
		EXPECT_FALSE(isSame("import a;\n", "export import a;\n"));
		// across a barrier
		EXPECT_FALSE(isSame("#include \"a\"\n/**/\n#include \"b\"\n", "#include \"a\"\n#include \"b\"\n/**/\n"));
		EXPECT_FALSE(isSame("#include \"a\"\n/**/\n#include \"b\"\n", "#include \"b\"\n/**/\n#include \"a\"\n"));
		EXPECT_FALSE(isSame("#include \"a\"\n#include \"c\"\n/**/\n", "#include \"a\"\n/**/\n#include \"c\"\n"));
		EXPECT_FALSE(isSame("#include \"a\"\n#define A\n#include \"b\"\n", "#include \"a\"\n#include \"b\"\n#define A\n"));
		// out of an `#if`
		EXPECT_FALSE(isSame("#ifdef A\n#include \"a\"\n#endif\n", "#include \"a\"\n#ifdef A\n#endif\n"));
		// the guard of an import of a header
		constexpr auto guarded = "#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport a;\n#endif\n";
		EXPECT_FALSE(isSame(guarded, "import a;\n", "a.hpp"));
		EXPECT_TRUE(isSame(guarded, "import a;\n", "a.cpp"));
	}

	TEST(LintIncludes, ABlockInsideBracesOrParenthesesStays) {
		expectKept("x.cpp", "int t[] = {\n#include \"z.inl\"\n#include \"b.inl\"\n};\n");
		// an X-macro file is included more than once on purpose
		expectKept("x.cpp", "int t[] = {\n#include \"a.inl\"\n#include \"a.inl\"\n};\n");
		expectKept("x.cpp", "f(\n#include \"z.inl\"\n#include \"b.inl\"\n);\n");
		expectKept("x.cpp", "extern \"C\" {\n#include \"b.h\"\n#include \"a.h\"\n}\n");
		expectKept("x.cpp", "namespace hg {\n#include \"b.hpp\"\n#include \"a.hpp\"\n}\n");
		// behind the closing brace
		expectFormat(
			"x.cpp",
			"struct A {};\n#include \"b.hpp\"\n#include \"a.hpp\"\n",
			"struct A {};\n#include \"a.hpp\"\n#include \"b.hpp\"\n"
		);
	}

	TEST(LintIncludes, ABlankLineInsideTheGuardEndsIt) {
		expectFormat(
			"x.cpp",
			"#include \"a.hpp\"\n#if not defined(HG_MODULE_INTERFACE_UNIT)\n\nimport x;\n#endif\n"
			"#include <spdlog/a.h>\n#include \"a.hpp\"\n",
			"#include \"a.hpp\"\n#if not defined(HG_MODULE_INTERFACE_UNIT)\n\nimport x;\n#endif\n\n"
			"#include <spdlog/a.h>\n\n/**/\n\n#include \"a.hpp\"\n"
		);
	}

	TEST(LintIncludes, ManyBlankLines) {
		auto text = String { "int a;\n" };
		for (auto i = 0; i < 50'000; ++i) {
			text += "\n";
		}

		text += "int b;\n";

		EXPECT_TRUE(findings(text, "a.cpp").empty());
	}

	TEST(LintIncludes, AnEditOfAnotherRuleInsideABlock) {
		expectFormat(
			"x.cpp",
			"#include \"b.hpp\" \n \n#include \"a.hpp\"\t\nint a; \n",
			"#include \"a.hpp\"\n#include \"b.hpp\"\nint a;\n"
		);
	}

	TEST(LintIncludes, AGuardedPartitionImportOfAHeaderKeepsTheBlock) {
		expectKept(
			"a.hpp",
			"#include \"c.hpp\"\n#include \"b.hpp\"\n#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport :A;\n#endif\n"
		);
	}

	TEST(LintIncludes, MixedLineEnds) {
		expectFormat(
			"x.cpp",
			"#include \"b.hpp\"\r\n#include \"a.hpp\"\nint a;\n",
			"#include \"a.hpp\"\r\n#include \"b.hpp\"\nint a;\n"
		);
	}

	TEST(LintIncludes, TheTokenCheckRefusesAChangeInsideBraces) {
		constexpr auto list = "int t[] = {\n#include \"b\"\n#include \"a\"\n};\n";
		EXPECT_TRUE(isSame(list, list));
		EXPECT_FALSE(isSame(list, "int t[] = {\n#include \"a\"\n#include \"b\"\n};\n"));
		EXPECT_FALSE(isSame("f(\n#include \"a\"\n#include \"a\"\n);\n", "f(\n#include \"a\"\n);\n"));
		EXPECT_FALSE(isSame("namespace a {\nimport b;\nimport a;\n}\n", "namespace a {\nimport a;\nimport b;\n}\n"));
		EXPECT_TRUE(isSame("{\n}\n#include \"b\"\n#include \"a\"\n", "{\n}\n#include \"a\"\n#include \"b\"\n"));
	}

	TEST(LintIncludes, BracesAreCountedPerBranchOfAConditional) {
		constexpr auto list = "#include \"z.inl\"\n#include \"b.inl\"\n";
		constexpr auto swapped = "#include \"b.inl\"\n#include \"z.inl\"\n";
		const auto kept = [&](const StringView head_, const StringView tail_) {
			const auto text = std::format("{}{}{}", head_, list, tail_);
			SCOPED_TRACE(text);
			expectKept("x.cpp", text);
			EXPECT_FALSE(isSame(text, std::format("{}{}{}", head_, swapped, tail_)));
		};

		constexpr auto closedTwice = "void f() {\n#if X\n}\n#else\n}\n#endif\n";
		kept(std::format("{}int t[] = {{\n", closedTwice), "};\n");
		kept(std::format("namespace n {{\n{}", closedTwice), "}\n");
		kept("void f() {\n#if X\n}\n#elif Y\n}\n#else\n}\n#endif\nint t[] = {\n", "};\n");
		// the branch which opens stays open
		kept("#if X\nint t[] = {\n#elif Y\n#else\n#endif\n", "};\n");
		// without `#else` no branch may be taken
		kept("namespace n {\n#if X\n}\n#endif\n", "");
		// closing and unmatched lines
		kept("}\nint t[] = {\n", "};\n");
		kept("#endif\nint t[] = {\n", "};\n");
		kept("#else\nint t[] = {\n", "};\n");
	}

	TEST(LintIncludes, BranchesWhichOpenOnceAreClosedOnce) {
		constexpr auto head = "#if X\nnamespace a {\n#else\nnamespace b {\n#endif\n}\n";
		expectFormat(
			"x.cpp",
			std::format("{}#include \"z.hpp\"\n#include \"b.hpp\"\n", head),
			std::format("{}#include \"b.hpp\"\n#include \"z.hpp\"\n", head)
		);
	}

	TEST(LintIncludes, ABlockInsideBracesClosesTheMainHeaderSlot) {
		expectFormat(
			"foo.cpp",
			"namespace a {\n#include \"q.hpp\"\n}\n#include \"z.hpp\"\n#include \"foo.hpp\"\n",
			"namespace a {\n#include \"q.hpp\"\n}\n#include \"foo.hpp\"\n#include \"z.hpp\"\n"
		);
	}

	TEST(LintIncludes, TheTokenCheckRefusesABarrierOutsideABlock) {
		EXPECT_FALSE(isSame("int a;\n", "/**/\nint a;\n"));
		EXPECT_FALSE(isSame("#include \"a\"\nint a;\n", "#include \"a\"\nint a;\n/**/\n"));
	}

	/**/

	namespace {
		Source parse(const StringView text_, const StringView path_) {
			auto source = Source::parse(String { path_ }, String { text_ });
			if (not source.has_value()) {
				ADD_FAILURE() << "does not lex: " << text_;
				return std::move(*Source::parse(String { path_ }, String {}));
			}

			return std::move(*source);
		}

		String formatted(const StringView text_, const StringView path_) {
			auto result = format(parse(text_, path_));
			if (not result.has_value()) {
				ADD_FAILURE() << "refused: " << text_;
				return {};
			}

			return std::move(*result);
		}

		void expectFormat(const StringView path_, const StringView text_, const StringView expected_) {
			EXPECT_EQ(formatted(text_, path_), expected_);
			EXPECT_EQ(formatted(expected_, path_), expected_);
		}

		void expectKept(const StringView path_, const StringView text_) {
			EXPECT_TRUE(findings(text_, path_).empty()) << text_;
			EXPECT_EQ(formatted(text_, path_), text_);
		}

		bool isSame(const StringView before_, const StringView after_, const StringView path_) {
			return haveSameTokens(parse(before_, path_), parse(after_, path_));
		}

		Vector<Finding> findings(const StringView text_, const StringView path_) {
			return check(parse(text_, path_), false);
		}
	}
}
