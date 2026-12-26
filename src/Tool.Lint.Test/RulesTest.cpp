#include "pch.h"

/**/

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <utility>

import Engine.Common;
import Engine.Diagnostics;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace hg::test {
	namespace {
		/* a finding's line and the text with its fix applied, empty without a fix */
		using Hits = Vector<std::pair<u32, String>>;

		[[nodiscard]] Hits run(const StringView rule_, const StringView text_, const StringView path_);

		void reports(const StringView rule_, const StringView text_, ref<const Hits> expected_, const StringView path_ = "a.cpp");

		void silent(const StringView rule_, const std::initializer_list<StringView> texts_, const StringView path_ = "a.cpp");
	}

	TEST(LintRules, TrailingWhitespace) {
		constexpr auto rule = "trailing-whitespace";
		reports(rule, "a; \nb;\t\n", { { 1, "a;\nb;\t\n" }, { 2, "a; \nb;\n" } });
		reports(rule, "a;\r\r\n", { { 1, "a;\r\n" } });
		reports(rule, "/* a  \n*/\n", { { 1, "/* a\n*/\n" } });
		reports(rule, "R\"(a)\" \n", { { 1, "R\"(a)\"\n" } });
		silent(rule, { "a;\r\nb;\r\n", "auto a = R\"(  \n\t\n)\";\n", "#define A R\"(  \n)\"\n" });

		reports(rule, "#define A \\ \n\tb\n", { { 1, "" } });
	}

	TEST(LintRules, FinalNewline) {
		constexpr auto rule = "final-newline";
		reports(rule, "a;", { { 1, "a;\n" } });
		reports(rule, "a;\r\nb;", { { 2, "a;\r\nb;\r\n" } });
		silent(rule, { "", "a;\r\n", "\xEF\xBB\xBF" });

		reports(rule, "a;\r\nb;\nc;", { { 3, "a;\r\nb;\nc;\n" } });

		// an appended line end would be spliced, and a last line of blanks becomes the end by losing them
		reports(rule, "a; \\", { { 1, "" } });
		reports(rule, "a; \\  ", { { 1, "" } });
		reports(rule, "int a;\n  ", { { 2, "" } });
	}

	TEST(LintRules, SpaceIndentation) {
		constexpr auto rule = "space-indentation";
		reports(rule, "{\n\ta;\n\tb;\n  c;\n}\n", { { 4, "" } });
		reports(rule, "{\n\ta;\n\t  b;\n}\n", { { 3, "" } });
		reports(rule, "{\n  a;\n  b;\n}\n", { { 2, "" }, { 3, "" } });
		silent(rule, {
			"{\n\t/*\n\t * a\n\t */\n}\n",
			"{\n\tauto a = R\"(\n  b)\";\n}\n"
		});

		silent(rule, { "{\n\ta;\n\t  /* b */\n}\n" });
	}

	TEST(LintRules, NolintAllowsTheNamedRuleOnItsLine) {
		silent(
			"void-pointer",
			{
				"void f(void* a_); // NOLINT(void-pointer): untyped C interface\n",
				"void f(void* a_); /* NOLINT(void-pointer): untyped C interface */\n",
				"void f(void* a_, void* b_); //NOLINT( raw-pointer , void-pointer ) : two of them\r\n",
				"void f(void* a_); // NOLINT(bugprone-x, void-pointer): shared with clang-tidy\n"
			}
		);
		reports("void-pointer", "void f(void* a_); // NOLINT(cref): other rule\n", { { 1, "" } });
		reports("void-pointer", "void f(void* a_); // NOLINT\n", { { 1, "" } });
		reports("void-pointer", "void f(void* a_); // see NOLINT(void-pointer): no\n", { { 1, "" } });
		reports("void-pointer", "auto a = \"// NOLINT(void-pointer): b\"; void f(void* a_);\n", { { 1, "" } });
		silent("specifier-order", { "static constexpr int a = 1; // NOLINT(specifier-order): kept\n" });
	}

	TEST(LintRules, NolintAboveTheLine) {
		const std::initializer_list<StringView> texts {
			"// NOLINT(void-pointer): untyped C interface\nvoid f(void* a_);\n",
			"{\r\n\t/* NOLINT(void-pointer): untyped C interface */\r\n\tvoid f(void* a_);\r\n}\r\n",
			"// NOLINT(void-pointer): a reason which\n// needs two lines\nvoid f(void* a_);\n",
			"/*\n\tNOLINT(void-pointer): untyped\n*/\nvoid f(void* a_);\n",
			"// NOLINT(void-pointer): one\n// NOLINT(cref): two\nvoid f(void* a_, cref<A> b_);\n",
			"\xEF\xBB\xBF// NOLINT(void-pointer): untyped\nvoid f(void* a_);\n"
		};
		silent("void-pointer", texts);
		silent("nolint-unused", texts);

		// not over a blank line, not past the first line of code, not from the end of a line of code
		reports("void-pointer", "// NOLINT(void-pointer): far\n\nvoid f(void* a_);\n", { { 3, "" } });
		reports("nolint-unused", "// NOLINT(void-pointer): far\n\nvoid f(void* a_);\n", { { 1, "" } });
		reports("void-pointer", "// NOLINT(void-pointer): one\nvoid f(void* a_);\nvoid g(void* a_);\n", { { 3, "" } });
		reports("void-pointer", "int a; // NOLINT(void-pointer): own line\nvoid f(void* a_);\n", { { 2, "" } });
		reports("nolint-unused", "// NOLINT(void-pointer): end of file", { { 1, "" } });
	}

	TEST(LintRules, NolintAllowsTheOrderOfItsWholeBlock) {
		const std::initializer_list<StringView> texts {
			"#include \"Engine.B/b.hpp\" // NOLINT(include-order): b first\n#include \"Engine.A/a.hpp\"\n",
			"#include \"Engine.B/b.hpp\"\n#include \"Engine.A/a.hpp\" // NOLINT(include-order): a last\n",
			"import B; // NOLINT(include-order): b first\nimport A;\n",
			"import C;\nimport B; /* NOLINT(include-order): c first */\nimport A;\n",
			"#if not defined(HG_MODULE_INTERFACE_UNIT) // NOLINT(include-order): b first\nimport B;\nimport A;\n#endif\n",
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport B;\nimport A;\n#endif // NOLINT(include-order): b first\n",
			"#include \"Engine.A/a.hpp\" // NOLINT(include-order): twice\n#include \"Engine.A/a.hpp\"\n",
			"#include \"Engine.A/a.hpp\"\n#include \"Engine.A/a.hpp\" // NOLINT(include-order): twice\n",
			"// NOLINT(include-order): b first\nimport B;\nimport A;\n",
			"import B;\n// NOLINT(include-order): a last\nimport A;\n",
			"import B;\n// NOLINT(include-order): a reason which\n// needs two lines\nimport A;\n",
			"import B;\r\n/* NOLINT(include-order): a reason which\r\n * needs two lines */\r\nimport A;\r\n",
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport B;\n// NOLINT(include-order): a\n// last\nimport A;\n#endif\n",
			"#include \"Engine.B/b.hpp\"\r\n\r\n/* NOLINT(include-order): a last */\r\n#include \"Engine.A/a.hpp\"\r\n",
			"#if not defined(HG_MODULE_INTERFACE_UNIT)\nimport B;\n// NOLINT(include-order): a last\nimport A;\n#endif\n"
		};
		silent("include-order", texts, "a.hpp");
		silent("nolint-unused", texts, "a.hpp");
		silent("include-order", { "import B; /* NOLINT(include-order, */ // cref): b\nimport A;\n" });

		reports("nolint-unused", "import A; // NOLINT(include-order): sorted\nimport B;\n", { { 1, "" } });
		reports("nolint-unused", "import A;\n// NOLINT(include-order): sorted\nimport B;\n", { { 2, "" } });
		reports("nolint-unused", "import A;\n// NOLINT(include-order): sorted\n// already\nimport B;\n", { { 2, "" } });
		reports("nolint-unused", "import A;\r\nimport B; /* NOLINT(include-order): sorted */\r\n", { { 2, "" } });
		reports("nolint-unused", "#include <a.hpp> // NOLINT(include-order): sorted\n\n#include \"b.hpp\"\n", { { 1, "" } });
		reports(
			"include-order",
			"import B;\nimport A;\n\nvoid f(); // NOLINT(include-order): not in the block\n",
			{ { 1, "import A;\nimport B;\n\nvoid f(); // NOLINT(include-order): not in the block\n" } }
		);
	}

	TEST(LintRules, NolintNeedsAReason) {
		constexpr auto rule = "nolint-reason";
		reports(rule, "void f(void* a_); // NOLINT(void-pointer)\n", { { 1, "" } });
		reports(rule, "void f(void* a_); // NOLINT(void-pointer):  \n", { { 1, "" } });
		reports(rule, "void f(void* a_); /* NOLINT(void-pointer): */\n", { { 1, "" } });
		reports(rule, "void f(void* a_); // NOLINT(void-pointer) untyped\n", { { 1, "" } });
		reports(rule, "void f(void* a_); // NOLINT(void-pointer): \\\n\n", { { 1, "" } });
		reports(rule, "void f(void* a_); /* NOLINT(void-pointer):\n * */\n", { { 1, "" } });
		silent(rule, { "a; // NOLINT(*-explicit-constructor)\n", "a; // NOLINT\n", "a; // NOLINT(\n", "a; //\n", "a; /**/\n" });
	}

	TEST(LintRules, NolintMustAllowSomething) {
		constexpr auto rule = "nolint-unused";
		reports(rule, "a; // NOLINT(void-pointer): nothing here\n", { { 1, "" } });
		reports(rule, "void f(void* a_); // NOLINT(void-pointer, cref): one is unused\n", { { 1, "" } });
		reports(rule, "a; // NOLINT(nolint-unused): not allowed\n", { { 1, "" } });
		silent(rule, { "void f(void* a_); // NOLINT(void-pointer): used\n", "a; // NOLINT(bugprone-x): other tool\n" });
		silent(rule, { "void f(void* a_ /* NOLINT(void-pointer): a */, void* b_ /* NOLINT(void-pointer): b */);\n" });

		// a rule which is off by default still counts as used
		const auto source = Source::parse(String { "a.cpp" }, String { "void f(int a_) {} // NOLINT(const-parameter): moved\n" });
		ASSERT_TRUE(source.has_value());
		EXPECT_TRUE(check(*source, false).empty());
		EXPECT_TRUE(check(*source, true).empty());
	}

	TEST(LintRules, SpecifierOrder) {
		constexpr auto rule = "specifier-order";
		reports(rule, "static constexpr int a = 1;\n", { { 1, "constexpr static int a = 1;\n" } });
		reports(rule, "\nstatic  inline\tconstexpr int a = 1;\n", { { 2, "\ninline  constexpr\tstatic int a = 1;\n" } });
		reports(rule, "static /* */ inline int a;\n", { { 1, "" } });
		silent(rule, { "inline constexpr static int a = 1;\n", "static int a; inline void f();\n// static inline\n" });

		// a macro may make a string of its argument
		reports(rule, "STR(static constexpr int);\nA(b, (static inline int));\n", { { 1, "" }, { 2, "" } });
	}

	TEST(LintRules, GuardBlankLine) {
		constexpr auto rule = "guard-blank-line";
		reports(rule, "if (a) {\n\treturn;\n}\nb();\n", { { 1, "if (a) {\n\treturn;\n}\n\nb();\n" } });
		reports(rule, "if constexpr (auto x = f(); x) continue;\r\n// c\r\nb();\r\n", {
			{ 1, "if constexpr (auto x = f(); x) continue;\r\n\r\n// c\r\nb();\r\n" }
		});
		reports(rule, "if (a) { x(); return T { 1 }; }\nb();\n", { { 1, "if (a) { x(); return T { 1 }; }\n\nb();\n" } });
		reports(rule, "if (a) { throw b; } c();\n", { { 1, "" } });
		reports(rule, "if (a) [[unlikely]] return;\nb();\n", { { 1, "if (a) [[unlikely]] return;\n\nb();\n" } });
		reports(rule, "if (a) return f(x);\nb();\n", { { 1, "if (a) return f(x);\n\nb();\n" } });
		reports(rule, "if (a) break; // why\nb();\n", { { 1, "" } });
		reports(rule, "if (a) {\n#ifndef NDEBUG\n\tx();\n#endif\n\treturn;\n}\nb();\n", {
			{ 1, "if (a) {\n#ifndef NDEBUG\n\tx();\n#endif\n\treturn;\n}\n\nb();\n" }
		});
		reports(rule, "if (a) {\n#if X\n\tx();\n#else\n\ty();\n#endif\n\treturn;\n}\nb();\n", {
			{ 1, "if (a) {\n#if X\n\tx();\n#else\n\ty();\n#endif\n\treturn;\n}\n\nb();\n" }
		});
		silent(rule, {
			"if (a) {\n\treturn;\n}\n \t\nb();\n",
			"{\n\tif (a) return;\n}\n",
			"if (a) {\n\treturn;\n} else {\n\tb();\n}\n",
			"if (a) return;\nelse b();\n",
			"if (a) return;\ncase 1: b();\n",
			"if (a) return;\ndefault: b();\n",
			"if (a) return;\n",
			"#define A if (a) return; \\\n  b();\nc();\n",
			"#if X\nif (a) return;\n#endif\nb();\n",
			"if (a) {\n\tif (b) return;\n}\n\nc();\n",
			"if (a) {\n\tif (b) {} else return;\n}\nc();\n",
			"if (a) x(); else if (b) return;\nc();\n"
		});

		silent(rule, {
			"#if X\nif (a) {\n#else\nif (b) {\n#endif\n\treturn;\n}\nc();\n",
			"if (a) {\n# elif X\n\treturn;\n}\nc();\n"
		});
		reports(rule, "if (a\n#if X\n\t&& b\n#endif\n) return;\nc();\n", {
			{ 1, "if (a\n#if X\n\t&& b\n#endif\n) return;\n\nc();\n" }
		});
		reports(rule, "a;\r\nif (a) return;\nb();\r\n", { { 2, "a;\r\nif (a) return;\n\nb();\r\n" } });
	}

	TEST(LintRules, ElseBlankLine) {
		constexpr auto rule = "else-blank-line";
		reports(rule, "if (a) {\n\tb();\n} else {\n}\n", { { 3, "if (a) {\n\tb();\n\n} else {\n}\n" } });
		reports(rule, "\tif (a) {\r\n\t\tb();\r\n\t} else if (c) {\r\n\t}\r\n", {
			{ 3, "\tif (a) {\r\n\t\tb();\r\n\r\n\t} else if (c) {\r\n\t}\r\n" }
		});
		silent(rule, { "if (a) {\n\tb();\n\n} else {\n}\n", "if (a) { b(); } else { c(); }\n", "if (a) {\n} else {\n}\n" });

		reports(rule, "a;\r\nif (a) {\n\tb();\n} else {\n}\r\n", { { 4, "a;\r\nif (a) {\n\tb();\n\n} else {\n}\r\n" } });
	}

	TEST(LintRules, AnonymousNamespaceLine) {
		constexpr auto rule = "anonymous-namespace-line";
		reports(rule, "namespace a::b { namespace {\n} }\n", { { 1, "" } });
		reports(rule, "\nnamespace { namespace c {\n} }\n", { { 2, "" } });
		silent(rule, { "namespace a {\n\tnamespace {\n\t}\n}\n", "namespace a { namespace b {} }\nusing namespace a; namespace {}\n" });

		silent(rule, { "namespace a = b; namespace { }\n", "namespace a {} namespace {}\n" });
	}

	TEST(LintRules, AliasAfterUsing) {
		constexpr auto rule = "alias-after-using";
		reports(rule, "namespace a = b;\nusing namespace c;\n", { { 1, "" } });
		reports(rule, "{\n\tnamespace a = b::c;\n\tint x {};\n\tusing namespace d;\n}\n", { { 2, "" } });
		silent(rule, { "using namespace c;\n\nnamespace a = b;\n", "{ namespace a = b; }\nusing namespace c;\n" });
	}

	TEST(LintRules, ConstantPrefix) {
		constexpr auto rule = "constant-prefix";
		reports(rule, "constexpr auto kSize = 4;\n", { { 1, "" } });
		reports(rule, "\ninline constexpr static Array<int, 2> kTable[] {};\n", { { 2, "" } });
		silent(rule, { "constexpr auto size = 4; constexpr int kind = 1;\n", "constexpr int kFold(int a_); if constexpr (kA) {}\n" });

		silent(rule, { "constexpr bool operator<(const T o_) const { return o_.x > kMax; }\n" });
	}

	TEST(LintRules, DetailNamespace) {
		constexpr auto rule = "detail-namespace";
		reports(rule, "namespace a_detail {}\n", { { 1, "" } });
		reports(rule, "\nnamespace a::b_details::c {}\n", { { 2, "" } });
		silent(rule, { "namespace detail {} using namespace a_detail;\n", "namespace b = a_detail; int c_detail;\n" });
	}

	TEST(LintRules, VoidPointer) {
		constexpr auto rule = "void-pointer";
		reports(rule, "void* a;\nconst void * b;\n", { { 1, "" }, { 2, "" } });
		reports(rule, "ptr<void> a;\nptr<const void> b;\n", { { 1, "" }, { 2, "" } });
		silent(rule, { "void f(void); ptr<void(int)> a; void (*b)(int);\n", "// void*\nauto a = \"void*\"; Fn<void> b;\n" });

		silent(rule, {
			"void operator delete(void* a_) noexcept;\n",
			"void operator delete[](void* a_, size_t b_);\n",
			"T operator\"\"_x(void* a_);\n"
		});
		silent(rule, {
			"void* operator new(size_t a_, void* b_);\n",
			"static void* operator new[](size_t a_);\n",
			"const void * T::operator new(size_t a_);\n"
		});
		reports(rule, "void* operatorNew();\nvoid* c;\n", { { 1, "" }, { 2, "" } });
	}

	TEST(LintRules, RawPointer) {
		constexpr auto rule = "raw-pointer";
		reports(rule, "void f(Array<T, 4 * 4>* a_);\nvoid g(decltype(a * b)* p_);\n", { { 1, "" }, { 2, "" } });
		reports(rule, "auto a = static_cast<Map<void*, V>*>(p);\nauto b = static_cast<void**>(p);\n", { { 1, "" }, { 2, "" } });
		silent(rule, { "auto a = static_cast<Map<K*, V>>(p);\n" });
		reports(rule, "void f(int* a_);\nint main(int argc_, char** argv_) {}\n", { { 1, "" }, { 2, "" } });
		reports(rule, "auto a = static_cast<const T*>(b);\nauto c = reinterpret_cast<T**>(b);\n", { { 1, "" }, { 2, "" } });
		reports(rule, "A(const T* a_) noexcept :\n\t_a(a_) {}\n", { { 1, "" } });
		reports(rule, "auto f = [](T* a_) {};\nbool operator==(T* a_) const;\n", { { 1, "" }, { 2, "" } });
		silent(rule, {
			"auto x = a * b_; f(a * b_); return f(a * b_);\n",
			"if (a * b_) {} while (a * b_) {}\n",
			"A() : _x(a * b_) {} B() : _x(1), _y(a * b_) {}\n",
			"auto x = c ? f(a * b_) : 0; auto y = static_cast<u32>(a * b_);\n",
			"void f(ptr<int> a_, int (*fn_)(int)) {}\nauto* p = q;\n"
		});

		silent(rule, {
			"void f(T C::* const member_);\n",
			"auto a = static_cast<T C::*>(q);\n",
			"std::vector<int> v(n * count_);\n",
			"make(a * b_)->run();\n",
			"table[index](a * b_);\n",
			"x = c > f(a * b_);\n",
			"MACRO(a * b_) { }\n",
			"A() : ::hg::Base(a * b_) {}\n",
			"void f(mref<T*> a_);\n",
			"void f(FnRef<void(std::byte*, u32)> fn_);\n",
			"void f(void* a_);\nauto b = static_cast<void*>(c);\nauto d = reinterpret_cast<const void*>(e);\n",
			"void operator delete(T* a_) noexcept;\nvoid* operator new[](size_t a_, T* b_);\n",
			"T operator\"\"_x(const char* a_, size_t b_);\n"
		});
		reports(rule, "void f(A<B<int>>* a_);\n", { { 1, "" } });
	}

	TEST(LintRules, Cref) {
		constexpr auto rule = "cref";
		reports(rule, "void f(cref<T> a_);\n", { { 1, "" } });
		reports(rule, "\n::hg::cref<T> a = b;\n", { { 2, "" } });
		silent(rule, { "auto a = std::cref(b);\n", "// cref<T>\nauto a = \"cref<T>\";\n" });

		silent(rule, { "auto a = std::cref<T>(x);\n" });
	}

	TEST(LintRules, OrderedContainer) {
		constexpr auto rule = "ordered-container";
		reports(rule, "std::map<int, int> a;\n::std::set<int> b;\n", { { 1, "" }, { 2, "" } });
		reports(rule, "std::unordered_multimap<int, int> a;\n", { { 1, "" } });
		silent(rule, { "std::span<int> a; DenseMap<int, int> map;\n", "#include <map>\n// std::map\nstd::ranges::set_union(a);\n" });
	}

	TEST(LintRules, ModuleIdentifier) {
		constexpr auto rule = "module-identifier";
		reports(rule, "auto module = f();\n", { { 1, "" } });
		reports(rule, "\nvoid f(ref<Module> module);\n", { { 2, "" } });
		silent(rule, { "module;\nexport module A.B;\nmodule :private;\n", "a.module = 1; return module;\n" });

		silent(rule, {
			"modules.add(*module); foo(x, &module);\n",
			"delete module;\n", "throw module;\n", "co_yield module;\n", "return module;\n",
			"return *module;\n", "x = a * module;\n"
		});
		silent(rule, {
			"if (ready && module) {}\n", "x = a > b && module;\n", "if (x > *module) {}\n", "sizeof module;\n"
		});
		reports(rule, "Module&& module;\n", { { 1, "" } });
		reports(rule, "Module* module;\nref<Module> module;\nconst auto& module = a;\n", { { 1, "" }, { 2, "" }, { 3, "" } });
	}

	TEST(LintRules, Cassert) {
		constexpr auto rule = "cassert";
		reports(rule, "#include <cassert>\n", { { 1, "" } });
		reports(rule, "\n  #  include <assert.h> // a\n", { { 2, "" } });
		silent(rule, { "#include <Engine.Asserts/Asserts.hpp>\n", "// #include <cassert>\nauto a = \"#include <cassert>\";\n" });
	}

	TEST(LintRules, PartitionOrder) {
		constexpr auto rule = "partition-order";
		constexpr auto path = "src/A/CxxModule.ixx";
		reports(rule, "export import :B;\nexport import :A;\n", { { 2, "" } }, path);
		reports(rule, "export import :Ab;\nexport import :A.C;\n", { { 2, "" } }, path);
		silent(rule, { "export import :A.C;\nexport import :Ab;\nexport import :b;\n", "export import Z;\nexport import A;\n" }, path);
		silent(rule, { "export import :B;\nexport import :A;\n" }, "src/A/Other.ixx");

		silent(rule, {
			"export import :ModuleSlotAccess;\nexport import :Modules;\n",
			"export import :SourceLoadOptions;\nexport import :SourceLoader;\n"
		}, path);
	}

	TEST(LintRules, ConstParameter) {
		constexpr auto rule = "const-parameter";
		reports(rule, "void f(int a_, const int b_);\n", { { 1, "" } });
		reports(rule, "void f([[maybe_unused]] int a_);\n", { { 1, "" } });
		reports(rule, "void f(T a_[4]);\n", { { 1, "" } });
		silent(rule, { "void f([[maybe_unused]] const int a_);\n", "void f(const T a_[4]);\n" });
		reports(rule, "void f(\n\tptr<const T> a_,\n\tArray<int, 2> b_ = {}\n) {}\n", { { 2, "" }, { 3, "" } });
		silent(rule, {
			"void f(const int a_, ref<const T> b_, T& c_, T&& d_, T* const e_);\n",
			"f(a_); auto x = g(T a_); decltype(a_) y;\n"
		});

		const auto source = Source::parse("a.cpp", "void f(int a_);\n");
		ASSERT_TRUE(source.has_value());
		EXPECT_TRUE(check(*source, false).empty());

		silent(rule, { "void f(mref<T> a_, ::hg::mref<T> b_);\n", "void f(T C::* const member_);\n", "make(a * b_) {}\n" });
		reports(rule, "void f(Array<int, N * 2> a_);\nvoid g(std::array<u8, sizeof(T) * 8> bits_);\n", { { 1, "" }, { 2, "" } });
		silent(rule, {
			"void f(_Inout_ ref<T> a_, _In_ _Const_ ::hg::cref<T> b_);\n",
			"void f(_In_reads_(count_) mref<T> a_, [[maybe_unused]] _Out_writes_(n_ * 2) ref<T> b_);\n"
		});
		reports(rule, "void f(_In_ u32 a_);\nvoid g(_In_reads_(count_) [[maybe_unused]] u32 b_);\n", { { 1, "" }, { 2, "" } });
		silent(rule, { "void f(IN mref<T> a_, OUT ref<T> b_);\n" });
		reports(rule, "void f(IN u32 a_);\nvoid g(OUT u32 b_);\n", { { 1, "" }, { 2, "" } });
		// a leading `_` alone does not make an annotation
		reports(rule, "void f(_Foo a_);\nvoid g(_foo_ b_);\n", { { 1, "" }, { 2, "" } });
		reports("raw-pointer", "void f(_In_reads_(n_) T* p_);\n", { { 1, "" } });
	}

	TEST(LintRules, Table) {
		ASSERT_EQ(rules().size(), 21u);
		for (ref<const RuleInfo> info : rules()) {
			EXPECT_EQ(info.byDefault, info.id != "const-parameter") << info.id;
		}
	}

	TEST(LintRules, Sorted) {
		const auto source = Source::parse("a.cpp", "void* a; std::map<int, int> b; \ncref<T> c;");
		ASSERT_TRUE(source.has_value());

		auto actual = Vector<StringView> {};
		for (ref<const Finding> finding : check(*source, false)) {
			actual.push_back(finding.rule);
		}

		const auto expected = Vector<StringView> {
			"void-pointer", "ordered-container", "trailing-whitespace", "cref", "final-newline"
		};
		EXPECT_EQ(actual, expected);
	}

	TEST(LintRules, OwnSourcesAreClean) {
		auto files = u32 { 0 };
		for (const auto bundle : { "Tool.Lint", "Tool.Lint.Main", "Tool.Lint.Test" }) {
			const auto directory = std::filesystem::path { HG_LINT_SOURCE_DIR } / bundle;
			auto error = std::error_code {};

			for (ref<const std::filesystem::directory_entry> entry : std::filesystem::directory_iterator { directory, error }) {
				const auto extension = entry.path().extension();
				if (extension != ".cpp" && extension != ".ccm" && extension != ".ixx" && extension != ".h") {
					continue;
				}

				auto stream = std::ifstream { entry.path(), std::ios::binary };
				const auto text = String { std::istreambuf_iterator<char> { stream }, std::istreambuf_iterator<char> {} };
				const auto source = Source::parse(String { entry.path().generic_string() }, text);
				ASSERT_TRUE(source.has_value()) << entry.path();

				++files;
				for (ref<const Finding> finding : check(*source, false)) {
					ADD_FAILURE() << source->path() << ':' << finding.line << ": " << finding.rule;
				}
			}
		}

		EXPECT_GE(files, 9u);
	}

	/**/

	namespace {
		Hits run(const StringView rule_, const StringView text_, const StringView path_) {
			const auto source = Source::parse(String { path_ }, String { text_ });
			if (not source.has_value()) {
				ADD_FAILURE() << "does not lex: " << text_;
				return {};
			}

			auto result = Hits {};
			for (ref<const Finding> finding : check(*source, true)) {
				if (finding.rule != rule_) {
					continue;
				}

				auto fixed = String {};
				if (finding.fix.has_value()) {
					fixed = String { text_ };
					fixed.replace(finding.fix->offset, finding.fix->length, finding.fix->replacement);
				}

				result.emplace_back(finding.line, std::move(fixed));
			}

			return result;
		}

		void reports(const StringView rule_, const StringView text_, ref<const Hits> expected_, const StringView path_) {
			SCOPED_TRACE(String { text_ });
			EXPECT_EQ(run(rule_, text_, path_), expected_);
		}

		void silent(const StringView rule_, const std::initializer_list<StringView> texts_, const StringView path_) {
			for (const auto text : texts_) {
				reports(rule_, text, {}, path_);
			}
		}
	}
}
