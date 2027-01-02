#include "pch.h"

/**/

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView);

		[[nodiscard]] Module parseOk(const StringView source_, const EntryKind entry_ = EntryKind::eCompute);

		/* "[lo, hi]" of the local `r`, followed by " s" for a subgroup value and " l" if that one is loose;
		 * "none" without a range */
		[[nodiscard]] std::string rangeOfLocal(ref<const Module> mod_);

		[[nodiscard]] std::string rangeOf(
			const StringView body_,
			const StringView localSize_ = "64, 1, 1",
			const StringView decls_ = ""
		);

		constexpr auto wholeU32 = "[0, 4294967295]";
		constexpr auto wholeS32 = "[-2147483648, 2147483647]";

		struct Case {
			StringView value;
			std::string expected;
		};

		void expectCases(std::initializer_list<Case> cases_);
	}

	TEST(RangeTest, Literals) {
		expectCases(
			{
				{ "7u", "[7, 7]" },
				{ "7", "[7, 7]" },
				{ "4294967295u", "[4294967295, 4294967295]" },
				{ "1.0", "none" },
				{ "true", "none" },
				{ "u32vec4(1u, 2u, 3u, 4u)", "none" }
			}
		);
	}

	TEST(RangeTest, ConstantsHaveTheirValueUnlessSpecialised) {
		EXPECT_EQ(rangeOf("let r = N + 1u;", "64, 1, 1", "const N: u32 = 4u;\n"), "[5, 5]");
		EXPECT_EQ(rangeOf("let r = N;", "64, 1, 1", "@spec (id = \"n\") const N: u32 = 4u;\n"), wholeU32);
		EXPECT_EQ(rangeOf("let r = N;", "64, 1, 1", "const M: u32 = 4u;\nconst N: u32 = M + 1u;\n"), "[5, 5]");
		EXPECT_EQ(
			rangeOf("let r = N;", "64, 1, 1", "@spec (id = \"m\") const M: u32 = 4u;\nconst N: u32 = M + 1u;\n"),
			wholeU32
		);
		constexpr auto toggled = "toggle Shadows : { Off, On } = Off;\n@when (Shadows == On) const N: u32 = 4u;\n";
		EXPECT_EQ(rangeOf("@when (Shadows == On) {\n\t\tlet r = N;\n\t}", "64, 1, 1", toggled), wholeU32);
	}

	TEST(RangeTest, BuiltinsFollowTheWorkgroupSize) {
		struct Size {
			StringView size;
			std::string index;
			std::string x;
			std::string y;
			std::string z;
			std::string num;
			std::string id;
			std::string reduce;
			std::string some;
			std::string exclusive;
		};

		const Size sizes[] = {
			{
				"1, 1, 1",
				"[0, 0]", "[0, 0]", "[0, 0]", "[0, 0]",
				"[1, 1] s", "[0, 0] s", "[1, 1] s", "[0, 1] s", "[0, 0] s"
			},
			/* a subgroup may exceed a small workgroup */
			{
				"4, 1, 1",
				"[0, 3]", "[0, 3]", "[0, 0]", "[0, 0]",
				"[1, 4] s", "[0, 3] s", "[1, 4] s", "[0, 4] s", "[0, 3] s"
			},
			{
				"8, 4, 2",
				"[0, 63]", "[0, 7]", "[0, 3]", "[0, 1]",
				"[1, 64] s", "[0, 63] s", "[1, 64] s", "[0, 64] s", "[0, 63] s"
			},
			{
				"16, 16, 1",
				"[0, 255]", "[0, 15]", "[0, 15]", "[0, 0]",
				"[1, 256] s", "[0, 255] s", "[1, 128] s", "[0, 128] s", "[0, 127] s"
			}
		};

		for (const auto& size : sizes) {
			SCOPED_TRACE(std::string { size.size });
			const auto of = [&](const StringView value_) {
				return rangeOf(String { "let r = " } + value_.data() + ";", size.size);
			};

			EXPECT_EQ(of("local_invocation_index"), size.index);
			EXPECT_EQ(of("local_invocation_id.x"), size.x);
			EXPECT_EQ(of("local_invocation_id.y"), size.y);
			EXPECT_EQ(of("local_invocation_id.z"), size.z);
			EXPECT_EQ(of("subgroup_size"), "[1, 128] s");
			EXPECT_EQ(of("subgroup_invocation_index"), "[0, 127] s");
			EXPECT_EQ(of("num_subgroups"), size.num);
			EXPECT_EQ(of("subgroup_id"), size.id);

			EXPECT_EQ(of("subgroup_count(true)"), size.reduce);
			EXPECT_EQ(of("subgroup_inclusive_count(true)"), size.reduce);
			EXPECT_EQ(of("subgroup_count(local_invocation_index == 0u)"), size.some);
			EXPECT_EQ(of("subgroup_inclusive_count(false)"), size.some);
			EXPECT_EQ(of("subgroup_exclusive_count(true)"), size.exclusive);
			EXPECT_EQ(of("subgroup_exclusive_count(local_invocation_index == 0u)"), size.exclusive);

			for (const auto count : { "subgroup_count", "subgroup_inclusive_count", "subgroup_exclusive_count" }) {
				EXPECT_EQ(of(String { count } + "(u32vec4(4294967295u, 0u, 0u, 0u))"), "[0, 128] s") << count;
			}
		}
	}

	TEST(RangeTest, WorkgroupFactsNeedAMain) {
		EXPECT_EQ(rangeOfLocal(parseOk("fn f() {\n\tlet r = local_invocation_index;\n}\n")), wholeU32);
		EXPECT_EQ(rangeOfLocal(parseOk("fn f() {\n\tlet r = local_invocation_id.x;\n}\n")), wholeU32);
	}

	TEST(RangeTest, WorkgroupFactsNeedAComputeEntry) {
		/* every bounded builtin is compute only, so the parser gives no such module: the entry is changed after it */
		auto mod = parseOk("fn main() {\n\tlet r = local_invocation_index;\n}\n");
		mod.entry = EntryKind::eFragment;
		EXPECT_EQ(rangeOfLocal(mod), wholeU32);
	}

	TEST(RangeTest, AnOversizedWorkgroupIsUnknown) {
		/* 2^32 invocations */
		const auto of = [](const StringView value_) {
			return rangeOf(String { "let r = " } + value_.data() + ";", "65536, 65536, 1");
		};
		EXPECT_EQ(of("local_invocation_index"), wholeU32);
		EXPECT_EQ(of("num_subgroups"), std::string { wholeU32 } + " s l");
		EXPECT_EQ(of("subgroup_id"), std::string { wholeU32 } + " s l");
		EXPECT_EQ(of("subgroup_count(true)"), "[1, 128] s");
		EXPECT_EQ(of("subgroup_count(local_invocation_index == 0u)"), "[0, 128] s");
		EXPECT_EQ(of("subgroup_exclusive_count(true)"), "[0, 127] s");
	}

	TEST(RangeTest, Operators) {
		expectCases(
			{
				{ "1u + 2u", "[3, 3]" },
				{ "4294967295u + 1u", wholeU32 },
				{ "2147483647 + 1", wholeS32 },
				{ "5u - 2u", "[3, 3]" },
				{ "0u - 1u", wholeU32 },
				{ "6u * 7u", "[42, 42]" },
				{ "(0 - 3) * 4", "[-12, -12]" },
				{ "4294967295u * 4294967295u", wholeU32 },
				{ "subgroup_size * 4294967295u", std::string { wholeU32 } + " s l" },
				{ "17u / 5u", "[3, 3]" },
				{ "(0 - 7) / 2", "[-3, -3]" },
				{ "7u / (0u - 1u)", wholeU32 },
				{ "local_invocation_index % 5u", "[0, 4]" },
				{ "3u % 5u", "[0, 3]" },
				{ "(0 - 7) % 3", "[-2, 0]" },
				{ "7u % (0u - 1u)", wholeU32 },
				{ "subgroup_size & 7u", "[0, 7] s" },
				{ "(0u - 1u) & (0u - 1u)", wholeU32 },
				{ "(0 - 1) & 3", wholeS32 },
				{ "5u | 2u", wholeU32 },
				{ "5u ^ 2u", wholeU32 },
				{ "256u >> 4u", "[16, 16]" },
				{ "(0 - 16) >> 2", "[-4, -4]" },
				{ "256u >> 32u", wholeU32 },
				{ "1u << 31u", "[2147483648, 2147483648]" },
				{ "3u << 31u", wholeU32 },
				{ "1 << 31", wholeS32 },
				/* the operands of a shift may differ in signedness */
				{ "1u << s32(local_invocation_index & 3u)", "[1, 8]" },
				{ "(0 - 16) >> 2u", "[-4, -4]" },
				{ "256u >> s32(0u - 1u)", wholeU32 },
				{ "min(subgroup_size, 16u)", "[1, 16] s" },
				{ "min(0u - 1u, 0u - 1u)", wholeU32 },
				{ "max(subgroup_size, 16u)", "[16, 128] s" },
				{ "max(0u - 1u, 3u)", "[3, 4294967295]" },
				{ "clamp(subgroup_size, 4u, 32u)", "[4, 32] s" },
				{ "clamp(5u, 0u - 1u, 3u)", wholeU32 },
				{ "s32(5u)", "[5, 5]" },
				{ "s32(0u - 1u)", wholeS32 },
				{ "s32(4294967295u)", wholeS32 },
				{ "u32(0 - 1)", wholeU32 },
				{ "local_invocation_index == 0u ? 3u : 9u", "[3, 9]" },
				{ "local_invocation_index == 0u ? 0u - 1u : 9u", wholeU32 },
				{ "subgroup_add(1u)", wholeU32 }
			}
		);
	}

	TEST(RangeTest, OperatorsPickTheRightCorners) {
		expectCases(
			{
				{ "subgroup_size + local_invocation_index", "[1, 191] s" },
				{ "subgroup_size + subgroup_invocation_index", "[1, 255] s l" },
				{ "(subgroup_size + subgroup_id) >> 1u", "[0, 95] s l" },
				{ "200u - subgroup_size", "[72, 199] s" },
				{ "local_invocation_index * subgroup_size", "[0, 8064] s" },
				{ "(s32(local_invocation_index) - 32) * 3", "[-96, 93]" },
				{ "(s32(local_invocation_index) - 32) * (s32(local_invocation_index) - 32)", "[-992, 1024]" },
				{ "256u / subgroup_size", "[2, 256] s" },
				{ "256u % subgroup_size", "[0, 127] s" },
				{ "(s32(local_invocation_index) - 32) % 5", "[-4, 4]" },
				{ "subgroup_size & local_invocation_index", "[0, 63] s" },
				{ "256u >> (local_invocation_index & 3u)", "[32, 256]" },
				{ "subgroup_size << (local_invocation_index & 3u)", "[1, 1024] s" },
				{ "min(subgroup_size, local_invocation_index + 4u)", "[1, 67] s" },
				{ "max(subgroup_size, local_invocation_index + 4u)", "[4, 128] s" },
				{ "clamp(local_invocation_index, 10u, 20u + (local_invocation_index & 3u))", "[10, 23]" },
				{ "local_invocation_index == 0u ? subgroup_size : local_invocation_index + 200u", "[1, 263] s" }
			}
		);
	}

	TEST(RangeTest, LocalsWrittenOnceCarryTheirRange) {
		EXPECT_EQ(rangeOf("let x = subgroup_size;\n\tlet r = x + 1u;"), "[2, 129] s");
		EXPECT_EQ(rangeOf("let x = 1u;\n\tlet l = &x;\n\tlet r = x;"), "[1, 1]");
		EXPECT_EQ(rangeOf("let x = 1u;\n\t{\n\t\tlet x = 2u;\n\t\tx = 3u;\n\t}\n\tlet r = x;"), "[1, 1]");
		EXPECT_EQ(rangeOf("let x = 1u;\n\tx = 1u;\n\t{\n\t\tlet x = 2u;\n\t\tlet r = x;\n\t}"), "[2, 2]");
		EXPECT_EQ(rangeOf("for (u32 i = 0u; i < 4u; ++i) {}\n\tlet i = 2u;\n\tlet r = i;"), "[2, 2]");
	}

	TEST(RangeTest, LocalsWrittenAgainAreUnknown) {
		constexpr auto bump = "fn bump(v: &mut u32) {\n\tv = 2u;\n}\n";
		for (const auto body : {
			"let x = 1u;\n\tx = 2u;\n\tlet r = x;",
			"let x = 1u;\n\tlet r = x;\n\tx += 1u;",
			"let x = 1u;\n\t++x;\n\tlet r = x;",
			"let x = 1u;\n\tx--;\n\tlet r = x;",
			"let x = 1u;\n\tlet l = &mut x;\n\tlet r = x;",
			"let x = 1u;\n\tbump(x);\n\tlet r = x;",
			"let x = 1u;\n\tfor (u32 i = 0u; i < 4u; ++i) {\n\t\tlet r = x;\n\t\tx = 5u;\n\t}",
			"let x: u32;\n\tlet r = x;",
			"for (u32 i = 0u; i < 4u; ++i) {\n\t\tlet r = i;\n\t}",
			"let x = 1u;\n\tlet l = &x;\n\tlet r = l;",
			"let x = 1u;\n\tlet l = &mut x;\n\tl = 2u;\n\tlet r = x;",
			"let x = 1u;\n\twhile (local_invocation_index > 99u) {\n\t\tlet r = x;\n\t\tx = 2u;\n\t}"
		}) {
			EXPECT_EQ(rangeOf(body, "64, 1, 1", bump), wholeU32) << body;
		}
	}

	TEST(RangeTest, AnArrayWithoutANameIsWarnedAboutWithoutOne) {
		const auto mod = parseOk(
			"fn get() -> u32[4] {\n\tlet a: u32[4];\n\treturn a;\n}\n"
			"@compute (local_size = [64, 1, 1])\nfn main() {\n\tlet r = get()[subgroup_invocation_index];\n}\n"
		);
		const auto warnings = checkAssumedSubgroupSize(mod);
		ASSERT_EQ(warnings.size(), 1uz);
		EXPECT_TRUE(StringView { warnings.front().message() }.starts_with("index can reach 127 but"));
	}

	TEST(RangeTest, ParametersAndLoadsAreUnknown) {
		EXPECT_EQ(rangeOfLocal(parseOk("fn f(p: u32) {\n\tlet r = p;\n}\nfn main() {}\n")), wholeU32);
		constexpr auto decls =
			"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n"
			"workgroup counter: u32;\n"
			"fn one() -> u32 {\n\treturn 1u;\n}\n";
		EXPECT_EQ(rangeOf("let r = buf.data[0];", "64, 1, 1", decls), wholeU32);
		EXPECT_EQ(rangeOf("let r = counter;", "64, 1, 1", decls), wholeU32);
		EXPECT_EQ(rangeOf("let r = one();", "64, 1, 1", decls), wholeU32);
	}

	/**/

	namespace {
		Opt<String> noIncludes(StringView) {
			return None;
		}

		Module parseOk(const StringView source_, const EntryKind entry_) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << source_.data() << "\n"
				<< (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		std::string rangeOfLocal(ref<const Module> mod_) {
			const auto ranges = analyzeRanges(mod_);
			for (const auto& stmt : mod_.stmts) {
				if (stmt.kind == StmtKind::eDeclareLocal && stmt.name == "r" && stmt.lhs.index < ranges.size()) {
					const auto& range = ranges[stmt.lhs.index];
					if (not range.has_value()) {
						return "none";
					}

					return "[" + std::to_string(range->lo) + ", " + std::to_string(range->hi) + "]" +
						(range->subgroup ? range->loose ? " s l" : " s" : "");
				}
			}

			return "no local 'r'";
		}

		std::string rangeOf(const StringView body_, const StringView localSize_, const StringView decls_) {
			std::string source { decls_.data(), decls_.size() };
			source += "@compute (local_size = [";
			source.append(localSize_.data(), localSize_.size());
			source += "])\nfn main() {\n\t";
			source.append(body_.data(), body_.size());
			source += "\n}\n";
			return rangeOfLocal(parseOk(StringView { source.data(), source.size() }));
		}

		void expectCases(std::initializer_list<Case> cases_) {
			for (const auto& [value, expected] : cases_) {
				std::string body { "let r = " };
				body.append(value.data(), value.size());
				body += ";";
				EXPECT_EQ(rangeOf(StringView { body.data(), body.size() }), expected) << body;
			}
		}
	}
}
