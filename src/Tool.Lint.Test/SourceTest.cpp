#include "pch.h"

/**/

#include <utility>

import Engine.Common;
import Engine.Diagnostics;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using Lexemes = Vector<std::pair<TokenKind, StringView>>;

		constexpr auto identifier = TokenKind::eIdentifier;
		constexpr auto number = TokenKind::eNumber;
		constexpr auto string = TokenKind::eString;
		constexpr auto character = TokenKind::eCharacter;
		constexpr auto punctuation = TokenKind::ePunctuation;
		constexpr auto comment = TokenKind::eComment;
		constexpr auto directive = TokenKind::eDirective;

		void expectTokens(const StringView text_, ref<const Lexemes> expected_);

		void expectFailure(const StringView text_, const StringView key_, const u32 line_);
	}

	TEST(LintSource, RawStrings) {
		expectTokens(R"x(R"(a // "b" \)")x", { { string, R"x(R"(a // "b" \)")x" } });
		expectTokens("u8R\"ab(\n)\" /* \n)ab\";", { { string, "u8R\"ab(\n)\" /* \n)ab\"" }, { punctuation, ";" } });
		expectTokens(R"x(LR"--()--" uR"()" UR"()")x", { { string, R"x(LR"--()--")x" }, { string, R"x(uR"()")x" }, { string, R"x(UR"()")x" } });
	}

	TEST(LintSource, Literals) {
		expectTokens(R"(u8"a" L'b' u"c"sv U'\'' "\\" 'x')", {
			{ string, R"(u8"a")" }, { character, "L'b'" }, { string, R"(u"c"sv)" },
			{ character, R"(U'\'')" }, { string, R"("\\")" }, { character, "'x'" }
		});
		expectTokens(R"("//x" "/*")", { { string, R"("//x")" }, { string, R"("/*")" } });
		expectTokens("\"a\\\r\nb\"", { { string, "\"a\\\r\nb\"" } });
		expectTokens("L x", { { identifier, "L" }, { identifier, "x" } });
	}

	TEST(LintSource, Numbers) {
		expectTokens("1'000 0x1'Fp-3 1.5e+10f .5 a.b", {
			{ number, "1'000" }, { number, "0x1'Fp-3" }, { number, "1.5e+10f" }, { number, ".5" },
			{ identifier, "a" }, { punctuation, "." }, { identifier, "b" }
		});
	}

	TEST(LintSource, Punctuation) {
		expectTokens("::->*<=>", {
			{ punctuation, "::" }, { punctuation, "->" }, { punctuation, "*" },
			{ punctuation, "<" }, { punctuation, "=" }, { punctuation, ">" }
		});
		expectTokens("n-->0", {
			{ identifier, "n" }, { punctuation, "-" }, { punctuation, "-" }, { punctuation, ">" }, { number, "0" }
		});
		expectTokens("a--->b", {
			{ identifier, "a" }, { punctuation, "-" }, { punctuation, "-" }, { punctuation, "->" }, { identifier, "b" }
		});
	}

	TEST(LintSource, Comments) {
		expectTokens("// a \"\n/* b\n' */x", { { comment, "// a \"" }, { comment, "/* b\n' */" }, { identifier, "x" } });
		expectTokens("// a \\\r\nb\r\nc", { { comment, "// a \\\r\nb" }, { identifier, "c" } });
		expectTokens("// a  \r\nb // c\t ", { { comment, "// a" }, { identifier, "b" }, { comment, "// c" } });
	}

	TEST(LintSource, Directives) {
		expectTokens("  #define A \\\n  1\nx", { { directive, "#define A \\\n  1" }, { identifier, "x" } });
		expectTokens("#if A // b\ny", { { directive, "#if A" }, { comment, "// b" }, { identifier, "y" } });
		expectTokens("#define A /*\n*/ 1\ny", { { directive, "#define A" }, { comment, "/*\n*/" }, { directive, "1" }, { identifier, "y" } });
		expectTokens("/* a */ #if 1", { { comment, "/* a */" }, { directive, "#if 1" } });
		expectTokens("#error don't\r\ny", { { directive, "#error don't" }, { identifier, "y" } });
		expectTokens("#define U \"//\" 1'000 // '", { { directive, "#define U \"//\" 1'000" }, { comment, "// '" } });
		expectTokens("a # b", { { identifier, "a" }, { punctuation, "#" }, { identifier, "b" } });
		expectTokens("a \\\n# b", { { identifier, "a" }, { punctuation, "\\" }, { punctuation, "#" }, { identifier, "b" } });
		expectTokens("\\\r\n#if 1", { { punctuation, "\\" }, { directive, "#if 1" } });
		expectTokens("#define A R\"(\n)\" 1\ny", { { directive, "#define A R\"(\n)\" 1" }, { identifier, "y" } });
		expectTokens("\xEF\xBB\xBF#if 1", { { directive, "#if 1" } });
	}

	TEST(LintSource, Unterminated) {
		expectFailure("a\n/* b\n", "unterminated-comment", 2);
		expectFailure("/*/", "unterminated-comment", 1);
		expectFailure("\n\"a\nb\"", "unterminated-string", 2);
		expectFailure("\"a\\", "unterminated-string", 1);
		expectFailure("x\n'a", "unterminated-character", 2);
		expectFailure("R\"(a)\n", "unterminated-string", 1);
		expectFailure("R\"ab", "unterminated-string", 1);
	}

	TEST(LintSource, InvalidUtf8) {
		expectFailure("a\n// \xC3", "invalid-utf8", 2);
		expectFailure("\xFF", "invalid-utf8", 1);
		expectFailure("\xED\xA0\x80", "invalid-utf8", 1);
		expectTokens("\"\xEF\xBF\xBD\"", { { string, "\"\xEF\xBF\xBD\"" } });
	}

	TEST(LintSource, Positions) {
		const auto source = Source::parse("a.cpp", "\xEF\xBB\xBFint a;\r\n\n\t/* b\n*/ c");
		ASSERT_TRUE(source.has_value());

		EXPECT_EQ(source->path(), "a.cpp");
		ASSERT_EQ(source->lineCount(), 4u);
		EXPECT_EQ(source->line(1), "int a;");
		EXPECT_EQ(source->line(2), "");
		EXPECT_EQ(source->line(4), "*/ c");
		EXPECT_EQ(source->line(0), "");
		EXPECT_EQ(source->line(5), "");

		struct Position {
			u32 offset, line, column;
		};
		const Position expected[] { { 3, 1, 1 }, { 7, 1, 5 }, { 8, 1, 6 }, { 13, 3, 2 }, { 21, 4, 4 } };

		ASSERT_EQ(source->tokens().size(), std::size(expected));
		for (auto i = size_t { 0 }; i < std::size(expected); ++i) {
			ref<const Token> token = source->tokens()[i];
			EXPECT_EQ(token.offset, expected[i].offset);
			EXPECT_EQ(token.line, expected[i].line);
			EXPECT_EQ(token.column, expected[i].column);
			EXPECT_EQ(source->text().substr(token.offset, token.text.size()), token.text);
		}
	}

	TEST(LintSource, EveryByteBelongsToOneToken) {
		const auto text = String { "#define A(x) \\\r\n  x /* y */ \\\n\n::b->c 'd' R\"(e f)\" // g \\\n h\r\n@ ` \\\n" };
		const auto source = Source::parse("a.cpp", text);
		ASSERT_TRUE(source.has_value());

		auto owners = Vector<u32>(text.size(), 0u);
		for (ref<const Token> token : source->tokens()) {
			for (auto i = size_t { 0 }; i < token.text.size(); ++i) {
				++owners[token.offset + i];
			}
		}

		for (auto i = size_t { 0 }; i < text.size(); ++i) {
			EXPECT_LE(owners[i], 1u) << i;
			if (StringView { " \t\r\n" }.find(text[i]) == StringView::npos) {
				EXPECT_EQ(owners[i], 1u) << i;
			}
		}
	}

	TEST(LintSource, Empty) {
		for (const auto text : { "", "\xEF\xBB\xBF" }) {
			const auto source = Source::parse("a.cpp", text);
			ASSERT_TRUE(source.has_value());
			EXPECT_TRUE(source->tokens().empty());
			EXPECT_EQ(source->lineCount(), 0u);
		}
	}

	TEST(LintSource, LineEndsAndBytesWhichWouldHideText) {
		// a lone `\r` ends a line for a compiler, the raw string would then be code for the lexer
		expectFailure("// note\rconst char* s = R\"(a  \nstatic constexpr  \n// b)\";", "lone-carriage-return", 1);
		expectFailure("a;\n\rb;\n", "lone-carriage-return", 2);
		expectFailure(StringView { "a;\n\0\n", 5 }, "nul-byte", 2);
		expectFailure("/\\\n/ a\n", "split-comment", 1);
		expectFailure("int a; /\\ \r\n\\\n* b */\n", "split-comment", 1);
		expectFailure("#define A /\\\n* b */\n", "split-comment", 1);

		// a split end of a comment, and a `\` which would splice only for some compilers
		expectFailure("/* a *\\\n/ auto s = R\"(x   \ny)\"; /* b */", "split-comment", 1);
		expectFailure("// c \\\r\r\nauto s = R\"(a   \r\nb)\"; // \"\r\n", "lone-carriage-return", 1);

		for (const auto text : { "a;\r\r\nb;\r", "a / \\\nb; // /\\\n/\n\"/\\\n/\";\n" }) {
			EXPECT_TRUE(Source::parse("a.cpp", text).has_value()) << text;
		}
	}

	TEST(LintSource, ViewsSurviveMoves) {
		auto parsed = Source::parse("a", "x");
		ASSERT_TRUE(parsed.has_value());

		const auto text = parsed->text();
		const auto token = parsed->tokens().front().text;
		const auto moved = std::move(*parsed);

		EXPECT_EQ(moved.text().data(), text.data());
		EXPECT_EQ(moved.tokens().front().text.data(), token.data());
	}

	TEST(LintSource, ViewsSurviveMoveAssignment) {
		auto parsed = Source::parse("a", "x");
		auto target = Source::parse("b", "y");
		ASSERT_TRUE(parsed.has_value());
		ASSERT_TRUE(target.has_value());

		const auto text = parsed->text();
		const auto token = parsed->tokens().front().text;
		*target = std::move(*parsed);

		EXPECT_EQ(target->text().data(), text.data());
		EXPECT_EQ(target->tokens().front().text.data(), token.data());
	}

	/**/

	namespace {
		void expectTokens(const StringView text_, ref<const Lexemes> expected_) {
			SCOPED_TRACE(String { text_ });
			const auto source = Source::parse("a.cpp", String { text_ });
			ASSERT_TRUE(source.has_value());

			auto actual = Lexemes {};
			for (ref<const Token> token : source->tokens()) {
				actual.emplace_back(token.kind, token.text);
			}

			EXPECT_EQ(actual, expected_);
		}

		void expectFailure(const StringView text_, const StringView key_, const u32 line_) {
			SCOPED_TRACE(String { text_ });
			const auto source = Source::parse("a.cpp", String { text_ });
			ASSERT_FALSE(source.has_value());

			ASSERT_NE(source.error().code(), nullptr);
			EXPECT_EQ(source.error().code()->key, key_);
			EXPECT_EQ(std::get<diag::SourceSpan>(source.error().primary()).line, line_);
		}
	}
}
