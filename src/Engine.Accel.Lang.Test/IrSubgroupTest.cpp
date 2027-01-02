#include "pch.h"

/**/

#include "IrSpirvText.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView);

		[[nodiscard]] Result<Module, Diagnostics> parse(const StringView source_, const EntryKind entry_ = EntryKind::eCompute);

		constexpr auto bufferDecl =
			"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n";
		constexpr auto pushDecl = "@input (mode = bind, id = \"p\", class = push) block p { u32 k; };\n";

		[[nodiscard]] String kernel(const StringView body_, const StringView functions_ = "");

		/* the only error of `source_` has `key_` and its primary span starts at `name_` */
		void expectErrorAt(const StringView source_, const EntryKind entry_, const StringView key_, const StringView name_);

		struct Operation {
			StringView value;
			StringView capability;
			StringView instruction;
			StringView group {};
			/* ballot instructions in the module */
			size_t ballots = 0uz;
		};

		constexpr auto countStore = "buf.data[i] = subgroup_count(true);";
		constexpr auto laneBranch = "if (local_invocation_index == 0u) { buf.data[0] = 1u; }";

		struct Split {
			String body;
			bool needed;
			String functions {};
			bool operates = true;
		};

		/* the result field, the execution mode and the extension: all three or none */
		void expectReconvergence(ref<const SpirvText> out_, const bool needed_, const StringView source_);

		/* the Build tier text of a module that needs the mode, checked for the mode and for validity */
		[[nodiscard]] String buildReconverging(const StringView source_);

		/* the label of every block that holds an `instruction_` */
		[[nodiscard]] Vector<String> blocksOf(const StringView text_, const StringView instruction_);

		/* a conditional branch leads to `block_` and its other arm does not go on into it */
		[[nodiscard]] bool behindBranch(const StringView text_, const StringView block_);
	}

	TEST(SubgroupTest, VariablesEmitOnlyTheBasicCapability) {
		auto mod = parse(
			"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n"
			"@compute (local_size = [64, 1, 1])\nfn main() {\n"
			"\tbuf.data[0] = subgroup_size + num_subgroups + subgroup_id + subgroup_invocation_index;\n}\n"
		);
		ASSERT_TRUE(mod.has_value()) << mod.error().front().message();
		const auto text = spirvTextOf(*mod);
		EXPECT_EQ(countOf(text, "OpCapability GroupNonUniform\n"), 1uz) << text;
		EXPECT_EQ(countOf(text, "GroupNonUniform"), 1uz) << text;
		for (const auto builtIn : { "SubgroupSize", "NumSubgroups", "SubgroupId", "SubgroupLocalInvocationId" }) {
			EXPECT_EQ(countOf(text, String { "BuiltIn " } + builtIn + "\n"), 1uz) << builtIn << "\n" << text;
		}
	}

	TEST(SubgroupTest, VariablesAreComputeOnly) {
		constexpr StringView source = "fn main() {\n\tlet a = subgroup_size;\n}\n";
		const auto res = parse(source, EntryKind::eFragment);
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		const auto& d = res.error().front();
		EXPECT_EQ(d.code()->key, "stage-unavailable") << d.message();
		const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.primary());
		ASSERT_NE(primary, nullptr);
		EXPECT_EQ(primary->begin, source.find("subgroup_size"));
	}

	TEST(SubgroupTest, EachOperationDeclaresOnlyItsCapability) {
		constexpr auto vote = StringView { "GroupNonUniformVote" };
		constexpr auto ballot = StringView { "GroupNonUniformBallot" };
		constexpr auto bitCount = StringView { "OpGroupNonUniformBallotBitCount" };
		constexpr Operation operations[] {
			{ "u32(subgroup_elect())", "GroupNonUniform", "OpGroupNonUniformElect" },
			{ "u32(subgroup_any(buf.data[i] > 3u))", vote, "OpGroupNonUniformAny" },
			{ "u32(subgroup_all(buf.data[i] > 3u))", vote, "OpGroupNonUniformAll" },
			{ "subgroup_ballot(buf.data[i] > 3u).x", ballot, "OpGroupNonUniformBallot", "", 1uz },
			{ "u32(subgroup_broadcast_first(f32(buf.data[i])))", ballot, "OpGroupNonUniformBroadcastFirst" },
			{ "u32(subgroup_broadcast_first(s32(buf.data[i])))", ballot, "OpGroupNonUniformBroadcastFirst" },
			{ "subgroup_broadcast_first(buf.data[i])", ballot, "OpGroupNonUniformBroadcastFirst" },
			{ "u32(subgroup_broadcast_first(buf.data[i] > 3u))", ballot, "OpGroupNonUniformBroadcastFirst" },
			{ "subgroup_count(buf.data[i] > 3u)", ballot, bitCount, "Reduce", 1uz },
			{ "subgroup_count(u32vec4(buf.data[i], 0u, 0u, 0u))", ballot, bitCount, "Reduce" },
			{ "subgroup_inclusive_count(buf.data[i] > 3u)", ballot, bitCount, "InclusiveScan", 1uz },
			{ "subgroup_inclusive_count(u32vec4(buf.data[i], 0u, 0u, 0u))", ballot, bitCount, "InclusiveScan" },
			{ "subgroup_exclusive_count(buf.data[i] > 3u)", ballot, bitCount, "ExclusiveScan", 1uz },
			{ "subgroup_exclusive_count(u32vec4(buf.data[i], 0u, 0u, 0u))", ballot, bitCount, "ExclusiveScan" }
		};

		const auto expectOnly = [](ref<const Operation> operation) {
			const auto source = kernel("buf.data[i] = " + String { operation.value } + ";");
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();
			for (const auto tier : { Tier::eDev, Tier::eBuild }) {
				const auto out = spirvAt(*mod, tier);
				ASSERT_TRUE(out.diagnostics.empty()) << source << out.diagnostics.front().message();
				EXPECT_EQ(countOf(out.text, "OpCapability GroupNonUniform"), 1uz) << source << out.text;
				EXPECT_EQ(countOf(out.text, "OpCapability " + String { operation.capability } + "\n"), 1uz) << source << out.text;
				EXPECT_NE(out.text.find(String { operation.instruction } + " "), String::npos) << source << out.text;
				EXPECT_NE(out.text.find(operation.group), String::npos) << source << out.text;
				EXPECT_EQ(countOf(out.text, "OpGroupNonUniformBallot "), operation.ballots) << source << out.text;
				EXPECT_TRUE(spirv::validate(out.result.words, "M").empty()) << source << out.text;
			}
		};

		for (const auto& operation : operations) {
			expectOnly(operation);
		}

		/* `{}` is the call, its argument has the type of the row */
		constexpr struct {
			StringView value;
			StringView add;
			StringView min;
			StringView max;
		} types[] {
			{ "u32({}(f32(buf.data[i])))", "FAdd", "FMin", "FMax" },
			{ "u32({}(s32(buf.data[i])))", "IAdd", "SMin", "SMax" },
			{ "{}(buf.data[i])", "IAdd", "UMin", "UMax" },
			{ "u32({}(f32vec3(f32(buf.data[i]), 1.0, 2.0)).x)", "FAdd", "FMin", "FMax" },
			{ "u32({}(s32vec2(s32(buf.data[i]), s32(1))).x)", "IAdd", "SMin", "SMax" },
			{ "{}(u32vec4(buf.data[i], 1u, 2u, 3u)).x", "IAdd", "UMin", "UMax" }
		};
		constexpr std::pair<StringView, StringView> groups[] {
			{ "", "Reduce" },
			{ "inclusive_", "InclusiveScan" },
			{ "exclusive_", "ExclusiveScan" }
		};
		for (const auto& type : types) {
			const std::pair<StringView, StringView> ops[] {
				{ "add", type.add }, { "min", type.min }, { "max", type.max }
			};
			for (const auto& [prefix, group] : groups) {
				for (const auto& [name, op] : ops) {
					auto value = String { type.value };
					value.replace(value.find("{}"), 2uz, "subgroup_" + String { prefix } + String { name });
					const auto instruction = "OpGroupNonUniform" + String { op };
					expectOnly({ value, "GroupNonUniformArithmetic", instruction, group });
				}
			}
		}
	}

	TEST(SubgroupTest, IntegerLiteralSumIsSigned) {
		const auto mod = parse(kernel("let a = subgroup_add(1);"));
		ASSERT_TRUE(mod.has_value()) << mod.error().front().message();
		const auto it = std::ranges::find_if(mod->exprs, [](ref<const Expr> e_) { return e_.name == "subgroup_add"; });
		ASSERT_NE(it, mod->exprs.end());
		EXPECT_EQ(mod->types[it->type.index].scalar, ScalarKind::eInt);
	}

	TEST(SubgroupTest, WrongTypesNameTheCall) {
		constexpr std::pair<StringView, StringView> calls[] {
			{ "subgroup_any(1u)", "subgroup_any" },
			{ "subgroup_count(1u)", "subgroup_count" },
			{ "subgroup_ballot(1.0)", "subgroup_ballot" },
			{ "subgroup_elect(true)", "subgroup_elect" },
			{ "subgroup_add(true)", "subgroup_add" },
			{ "subgroup_min(1u, 2u)", "subgroup_min" }
		};
		for (const auto& [call, name] : calls) {
			expectErrorAt(kernel("let a = " + String { call } + ";"), EntryKind::eCompute, "no-matching-overload", name);
		}
	}

	TEST(SubgroupTest, OperationsAreComputeOnly) {
		constexpr StringView source = "fn main() {\n\tlet a = subgroup_any(true);\n}\n";
		for (const auto entry : { EntryKind::eFragment, EntryKind::eVertex }) {
			expectErrorAt(source, entry, "stage-unavailable", "subgroup_any");
		}
	}

	TEST(SubgroupTest, UserFunctionShadowsSubgroupBuiltin) {
		const auto mod = parse(
			kernel("buf.data[i] = u32(subgroup_any(i > 3u));", "fn subgroup_any(x: bool) -> bool { return x; }\n")
		);
		ASSERT_TRUE(mod.has_value()) << mod.error().front().message();
		const auto text = spirvTextOf(*mod);
		EXPECT_EQ(countOf(text, "OpGroupNonUniform"), 0uz) << text;
	}

	TEST(SubgroupTest, ReconvergenceOnlyWhereInvocationsCanPart) {
		const auto s = String { countStore };
		const auto branch = String { laneBranch };
		const Split splits[] {
			{ s, false },
			{ "if (subgroup_id == 0u) { " + s + " }", false },
			{ "for (let j = 0u; j < 4u; ++j) { " + s + " }", false },
			{ branch, false, "", false },
			{ "if (local_invocation_index == 0u) { buf.data[0] = subgroup_id; }", false, "", false },
			{ "if (local_invocation_index == 0u) { " + s + " }", true },
			{ s + " " + branch, true },
			{ branch + " " + s, true },
			{ "let j = 0u; while (j < local_invocation_index) { ++j; } " + s, true },
			{ "if (local_invocation_index > 0u && subgroup_any(true)) { " + s + " }", true },
			{ "let a = local_invocation_index > 0u && subgroup_any(true); " + s, true },
			{ "let a = local_invocation_index > 0u || subgroup_any(true); " + s, true },
			{ "let a = local_invocation_index > 0u ? 1u : 2u; " + s, true },
			{ "let j = 0u; while (j < 8u) { if (j >= local_invocation_index) { break; } ++j; } " + s, true },
			{ "let j = 0u; while (j < 8u) { if (j >= 4u) { break; } ++j; } " + s, false },
			{ "let a = num_subgroups > 1u && local_invocation_index > 0u; " + s, false },
			{ "let a = subgroup_any(true) || local_invocation_index > 0u; " + s, false },
			{ "let a = subgroup_id == 0u ? local_invocation_index : 2u; " + s, false },
			{ "buf.data[local_invocation_index > 0u ? 1u : 0u] = 1u; " + s, true },
			{ "buf.data[0] = twice(local_invocation_index > 0u ? 1u : 2u); " + s, true, "fn twice(v: u32) -> u32 { return v + v; }\n" },
			{ "split(); " + s, true, "fn split() { " + branch + " }\n" },
			{ "buf.data[i] = 1u;", false, "fn unused() { " + branch + " buf.data[0] = subgroup_count(true); }\n", false }
		};

		for (const auto& [body, needed, functions, operates] : splits) {
			const auto source = kernel(body, functions);
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();
			const auto out = spirvOf(*mod);
			ASSERT_TRUE(out.diagnostics.empty()) << source << out.diagnostics.front().message();
			expectReconvergence(out, needed, source);
			EXPECT_EQ(not out.result.subgroupOperations.empty(), operates) << source;
		}
	}

	TEST(SubgroupTest, OperationsAreSortedAndUnique) {
		const auto mod = parse(kernel(String { countStore } + " " + countStore + " let a = subgroup_any(true);"));
		ASSERT_TRUE(mod.has_value()) << mod.error().front().message();
		const auto out = spirvOf(*mod);
		ASSERT_TRUE(out.diagnostics.empty()) << out.diagnostics.front().message();
		EXPECT_EQ(out.result.subgroupOperations, (Vector<String> { "subgroup_any", "subgroup_count" }));
	}

	TEST(SubgroupTest, BuildTierKeepsTheBlockRule) {
		const auto source = kernel(
			"let sum = 0u;\n"
			"\tfor (let j = 0u; j < 4u; ++j) {\n"
			"\t\tif (j == local_invocation_index) { continue; }\n"
			"\t\tif (local_invocation_index > 32u) {\n"
			"\t\t\tif (j > 2u) { break; }\n"
			"\t\t}\n"
			"\t\tif (local_invocation_index == 63u) { return; }\n"
			"\t\tsum = sum + subgroup_count(true) + once();\n"
			"\t}\n"
			"\tbuf.data[i] = sum;",
			"fn once() -> u32 { return subgroup_count(true); }\n"
		);
		EXPECT_FALSE(buildReconverging(source).empty());
	}

	TEST(SubgroupTest, BuildRemovesDeadLocalsWithReconvergence) {
		const auto text = buildReconverging(
			kernel(
				"let dead = i;\n"
				"\tdead = 2u;\n"
				"\tlet a = i;\n"
				"\tlet b = a;\n"
				"\tlet c = twice(b);\n"
				"\tlet unused = i * 3u;\n"
				"\tbuf.data[i] = c + subgroup_count(true);\n"
				"\tif (i == 0u) { buf.data[0] = 1u; }",
				"fn twice(v: u32) -> u32 { return v + v; }\n"
			)
		);
		EXPECT_EQ(countOf(text, "OpVariable %_ptr_Function"), 0uz) << text;
		EXPECT_EQ(countOf(text, "OpStore "), 2uz) << text;
	}

	TEST(SubgroupTest, BuildKeepsGroupOpInBreakBlock) {
		/* the language takes the condition, the optimizer folds it: the `break` is the only exit */
		const auto text = buildReconverging(
			kernel(
				"let sum = 0u;\n"
				"\tlet j = 0u;\n"
				"\twhile (0u < 1u) {\n"
				"\t\tif (j >= i) {\n"
				"\t\t\tsum = subgroup_count(true);\n"
				"\t\t\tbreak;\n"
				"\t\t}\n"
				"\t\t++j;\n"
				"\t}\n"
				"\tbuf.data[i] = sum;"
			)
		);
		EXPECT_EQ(countOf(text, "OpLoopMerge "), 1uz) << text;
		EXPECT_EQ(countOf(text, "OpBranchConditional "), 1uz) << text;
		const auto blocks = blocksOf(text, "OpGroupNonUniformBallotBitCount");
		ASSERT_EQ(blocks.size(), 1uz) << text;
		EXPECT_FALSE(text.contains("OpLoopMerge " + blocks.front() + " ")) << blocks.front() << "\n" << text;
		EXPECT_TRUE(behindBranch(text, blocks.front())) << blocks.front() << "\n" << text;
	}

	TEST(SubgroupTest, BuildKeepsGroupOpUnderLaneBranch) {
		const auto text = buildReconverging(
			kernel(
				"let a = subgroup_count(true);\n"
				"\tlet b = 0u;\n"
				"\tif (i > 3u) { b = subgroup_count(true); }\n"
				"\tbuf.data[i] = a + b;"
			)
		);
		for (const auto instruction : { "OpGroupNonUniformBallot", "OpGroupNonUniformBallotBitCount" }) {
			const auto blocks = blocksOf(text, instruction);
			ASSERT_EQ(blocks.size(), 2uz) << instruction << "\n" << text;
			EXPECT_FALSE(behindBranch(text, blocks.front())) << blocks.front() << "\n" << text;
			EXPECT_TRUE(behindBranch(text, blocks.back())) << blocks.back() << "\n" << text;
		}
	}

	TEST(SubgroupTest, BuildKeepsGroupOpBehindEarlyReturn) {
		const auto text = buildReconverging(
			kernel(
				"buf.data[i] = count(i > 3u);",
				"fn count(c: bool) -> u32 {\n"
				"\tif (c) { return 0u; }\n"
				"\treturn subgroup_count(true);\n"
				"}\n"
			)
		);
		EXPECT_EQ(countOf(text, "OpFunctionCall "), 0uz) << text;
		const auto blocks = blocksOf(text, "OpGroupNonUniformBallotBitCount");
		ASSERT_EQ(blocks.size(), 1uz) << text;
		EXPECT_TRUE(behindBranch(text, blocks.front())) << blocks.front() << "\n" << text;
	}

	TEST(SubgroupTest, BuildFoldsOperationOnUniformValue) {
		struct Fold {
			StringView name;
			StringView capability;
			StringView instruction;
			StringView first;
			StringView second;
			/* of the result, for a vector */
			StringView member {};
		};
		constexpr Fold folds[] {
			{ "subgroup_any", "GroupNonUniformVote", "OpGroupNonUniformAny", "subgroup_id > 0u", "p.k > 0u" },
			{ "subgroup_all", "GroupNonUniformVote", "OpGroupNonUniformAll", "subgroup_id > 0u", "p.k > 0u" },
			{ "subgroup_min", "GroupNonUniformArithmetic", "OpGroupNonUniformUMin", "subgroup_id", "p.k" },
			{ "subgroup_max", "GroupNonUniformArithmetic", "OpGroupNonUniformUMax", "subgroup_id", "p.k" },
			{ "subgroup_broadcast_first", "GroupNonUniformBallot", "OpGroupNonUniformBroadcastFirst",
				"subgroup_id", "p.k" },
			{ "subgroup_min", "GroupNonUniformArithmetic", "OpGroupNonUniformFMin", "f32(subgroup_id)", "f32(p.k)" },
			{ "subgroup_max", "GroupNonUniformArithmetic", "OpGroupNonUniformFMax", "f32(subgroup_id)", "f32(p.k)" },
			{ "subgroup_broadcast_first", "GroupNonUniformBallot", "OpGroupNonUniformBroadcastFirst",
				"subgroup_id > 0u", "p.k > 0u" },
			{ "subgroup_broadcast_first", "GroupNonUniformBallot", "OpGroupNonUniformBroadcastFirst",
				"u32vec2(subgroup_id, 1u)", "u32vec2(p.k, 1u)", ".x" }
		};
		for (const auto& fold : folds) {
			for (const auto operand : { fold.first, fold.second }) {
				const auto call = String { fold.name } + "(" + String { operand } + ")";
				const auto source = kernel("buf.data[i] = u32(" + call + String { fold.member } + ");", pushDecl);
				const auto mod = parse(source);
				ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();

				const auto dev = spirvAt(*mod, Tier::eDev);
				ASSERT_TRUE(dev.diagnostics.empty()) << source << dev.diagnostics.front().message();
				EXPECT_EQ(countOf(dev.text, String { fold.instruction } + " "), 1uz) << source << dev.text;
				EXPECT_EQ(dev.result.subgroupOperations, Vector<String> { String { fold.name } }) << source;

				const auto build = spirvAt(*mod, Tier::eBuild);
				ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
				EXPECT_TRUE(spirv::validate(build.result.words, "M").empty()) << source << build.text;
				EXPECT_EQ(countOf(build.text, "OpGroupNonUniform"), 0uz) << source << build.text;
				EXPECT_EQ(countOf(build.text, "OpCapability " + String { fold.capability } + "\n"), 0uz) << source;
				EXPECT_TRUE(build.result.subgroupOperations.empty()) << source;
			}
		}
	}

	TEST(SubgroupTest, BuildKeepsOperationWhichCombinesValues) {
		constexpr std::pair<StringView, StringView> kept[] {
			{ "buf.data[i] = subgroup_min(i);", "OpGroupNonUniformUMin" },
			{ "buf.data[i] = subgroup_broadcast_first(buf.data[i]);", "OpGroupNonUniformBroadcastFirst" },
			{ "let a = 0u; if (i > 3u) { a = 1u; } buf.data[i] = subgroup_max(a);", "OpGroupNonUniformUMax" },
			{ "buf.data[i] = subgroup_add(p.k);", "OpGroupNonUniformIAdd" },
			{ "buf.data[i] = subgroup_inclusive_min(p.k);", "OpGroupNonUniformUMin" },
			{ "buf.data[i] = subgroup_exclusive_max(p.k);", "OpGroupNonUniformUMax" },
			{ "buf.data[i] = subgroup_count(p.k > 0u);", "OpGroupNonUniformBallotBitCount" },
			{ "buf.data[i] = subgroup_inclusive_add(p.k);", "OpGroupNonUniformIAdd" },
			{ "buf.data[i] = subgroup_inclusive_max(p.k);", "OpGroupNonUniformUMax" },
			{ "buf.data[i] = subgroup_exclusive_add(p.k);", "OpGroupNonUniformIAdd" },
			{ "buf.data[i] = subgroup_exclusive_min(p.k);", "OpGroupNonUniformUMin" },
			/* locals of loops which the threads leave, or continue, apart */
			{ "let n = 0u; let j = 0u; while (j < i) { n += 1u; j += 1u; } buf.data[i] = subgroup_max(n);",
				"OpGroupNonUniformUMax" },
			{ "let n = 0u; for (let j = 0u; j < p.k; ++j) { n = j; if (j >= i) { break; } } "
				"buf.data[i] = subgroup_max(n);",
				"OpGroupNonUniformUMax" },
			{ "let n = 0u; while (n < p.k) { n += 1u; if (n > i) { continue; } buf.data[i] = subgroup_max(n); }",
				"OpGroupNonUniformUMax" },
			/* the operand stays, once */
			{ "buf.data[i] = subgroup_min(subgroup_add(buf.data[i]));", "OpGroupNonUniformIAdd" }
		};
		for (const auto& [body, instruction] : kept) {
			const auto source = kernel(body, pushDecl);
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();
			const auto build = spirvAt(*mod, Tier::eBuild);
			ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
			EXPECT_EQ(countOf(build.text, String { instruction } + " "), 1uz) << source << build.text;
		}
	}

	TEST(SubgroupTest, FoldedOperationsNeedNoReconvergence) {
		const auto folded = String { "if (i == 0u) { buf.data[0] = subgroup_min(p.k); }" };
		const std::pair<String, bool> splits[] {
			{ folded, false },
			{ folded + " buf.data[i] = subgroup_count(true);", true }
		};
		for (const auto& [body, needed] : splits) {
			const auto source = kernel(body, pushDecl);
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();

			const auto dev = spirvAt(*mod, Tier::eDev);
			ASSERT_TRUE(dev.diagnostics.empty()) << source << dev.diagnostics.front().message();
			expectReconvergence(dev, true, source);

			const auto build = spirvAt(*mod, Tier::eBuild);
			ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
			expectReconvergence(build, needed, source);
		}
	}

	TEST(SubgroupTest, BuildFoldsComparisonDecidedByRange) {
		struct Comparison {
			StringView condition;
			/* what Build decides; none when the comparison stays */
			Opt<bool> result;
			u32 size = 64u;
		};
		constexpr Comparison comparisons[] {
			{ "subgroup_size > 128u", false },
			{ "subgroup_invocation_index >= 128u", false },
			{ "subgroup_count(true) == 0u", false },
			{ "subgroup_id >= 64u", false },
			{ "num_subgroups > 64u", false },
			{ "128u < subgroup_size", false },
			{ "subgroup_size >= 1u", true },
			{ "subgroup_invocation_index <= 127u", true },
			{ "subgroup_size != 0u", true },
			{ "subgroup_id == 0u", true, 1u },
			{ "subgroup_id != 0u", false, 1u },
			{ "subgroup_size > 127u", {} },
			{ "subgroup_size >= 2u", {} },
			{ "subgroup_size <= 127u", {} },
			{ "subgroup_size < 128u", {} },
			{ "subgroup_size == 1u", {} },
			{ "subgroup_size != 64u", {} },
			{ "subgroup_id == subgroup_id", {} },
			/* A5: a partial subgroup still counts its indices up to 128, a mask may have any bit set */
			{ "subgroup_invocation_index < 4u", {}, 4u },
			{ "subgroup_count(u32vec4(buf.data[i], 0u, 0u, 0u)) > 4u", {}, 4u },
			/* the write and the call have to happen */
			{ "min(atomic_add(buf.data[0], 1u), 3u) + subgroup_size > 0u", {} },
			{ "0u < subgroup_size + min(next(), 3u)", {} },
			/* s32 with a negative bound, decided and touching it; a unary minus has no range */
			{ "s32(subgroup_size) - 129 >= 0 - 128", true },
			{ "s32(subgroup_size) - 129 < 0 - 128", false },
			{ "s32(subgroup_size) - 129 > 0 - 128", {} },
			{ "s32(subgroup_size) - 129 <= 0 - 128", {} }
		};
		for (const auto& [condition, result, size] : comparisons) {
			const auto source = String { bufferDecl } +
				"fn next() -> u32 { return atomic_add(buf.data[0], 1u); }\n@compute (local_size = [" +
				String { std::to_string(size) } + ", 1, 1])\nfn main() {\n\tlet i = local_invocation_index;\n\tif (" +
				String { condition } + ") { buf.data[i] = 7u; }\n}\n";
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();

			const auto dev = spirvAt(*mod, Tier::eDev);
			ASSERT_TRUE(dev.diagnostics.empty()) << source << dev.diagnostics.front().message();
			EXPECT_EQ(countOf(dev.text, "OpBranchConditional "), 1uz) << source << dev.text;

			const auto build = spirvAt(*mod, Tier::eBuild);
			ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
			EXPECT_TRUE(spirv::validate(build.result.words, "M").empty()) << source << build.text;
			EXPECT_EQ(countOf(build.text, "OpBranchConditional "), result.has_value() ? 0uz : 1uz)
				<< source << build.text;
			/* the guarded store goes only with a comparison decided as false */
			EXPECT_EQ(countOf(build.text, " %uint_7") != 0uz, result.value_or(true)) << source << build.text;
		}
	}

	TEST(SubgroupTest, BuildKeepsValueOfDecidedComparison) {
		struct Program {
			StringView body;
			/* which of the stored values 7 and 8 are left in the Build output */
			bool seven;
			bool eight;
			StringView functions {};
			/* a comparison stays, so a branch does */
			bool branches = false;
		};
		constexpr Program programs[] {
			{ "while (subgroup_size > 128u) { buf.data[i] = 7u; } buf.data[0] = 8u;", false, true },
			{ "while (subgroup_size >= 1u) { buf.data[i] = 7u; break; }", true, false },
			{ "if (i == 0u && subgroup_size > 128u) { buf.data[i] = 7u; } else { buf.data[i] = 8u; }", false, true },
			{ "if (i == 0u && subgroup_size >= 1u) { buf.data[i] = 7u; } else { buf.data[i] = 8u; }", true, true },
			{ "buf.data[i] = subgroup_size > 128u ? 7u : 8u;", false, true },
			{ "buf.data[i] = subgroup_size >= 1u ? 7u : 8u;", true, false },
			{
				"let a = 128u; let b = 0u; probe(a, 8u); probe(b, 7u);", true, true,
				/* `limit` is read through a reference, so the comparison is not folded */
				"fn probe(limit: &mut u32, v: u32) { if (subgroup_size > limit) { buf.data[v] = v; } }\n",
				true
			}
		};
		for (const auto& [body, seven, eight, functions, branches] : programs) {
			const auto source = kernel(String { body }, String { functions });
			const auto mod = parse(source);
			ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();

			const auto build = spirvAt(*mod, Tier::eBuild);
			ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
			EXPECT_TRUE(spirv::validate(build.result.words, "M").empty()) << source << build.text;
			EXPECT_EQ(countOf(build.text, " %uint_7") != 0uz, seven) << source << build.text;
			EXPECT_EQ(countOf(build.text, " %uint_8") != 0uz, eight) << source << build.text;
			if (branches) {
				EXPECT_NE(countOf(build.text, "OpBranchConditional "), 0uz) << source << build.text;
			}
		}
	}

	TEST(SubgroupTest, FoldedComparisonRequiresNothing) {
		const auto source = kernel(
			"if (i == 0u) { buf.data[0] = 1u; } if (subgroup_count(true) == 0u) { buf.data[i] = 2u; }"
		);
		const auto mod = parse(source);
		ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();

		const auto dev = spirvAt(*mod, Tier::eDev);
		ASSERT_TRUE(dev.diagnostics.empty()) << source << dev.diagnostics.front().message();
		EXPECT_EQ(dev.result.subgroupOperations, Vector<String> { "subgroup_count" }) << source;
		expectReconvergence(dev, true, source);

		const auto build = spirvAt(*mod, Tier::eBuild);
		ASSERT_TRUE(build.diagnostics.empty()) << source << build.diagnostics.front().message();
		EXPECT_EQ(countOf(build.text, "OpGroupNonUniform"), 0uz) << source << build.text;
		EXPECT_EQ(countOf(build.text, "OpCapability GroupNonUniformBallot\n"), 0uz) << source << build.text;
		EXPECT_TRUE(build.result.subgroupOperations.empty()) << source;
		expectReconvergence(build, false, source);
	}
}

/**/

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Result<Module, Diagnostics> parse(const StringView source_, const EntryKind entry_) {
			return parseModule("M", source_, entry_, ModuleResolver { noIncludes });
		}

		[[nodiscard]] String kernel(const StringView body_, const StringView functions_) {
			return String { bufferDecl } + String { functions_ } + "@compute (local_size = [64, 1, 1])\nfn main() {\n" +
				"\tlet i = local_invocation_index;\n\t" + String { body_ } + "\n}\n";
		}

		void expectErrorAt(const StringView source_, const EntryKind entry_, const StringView key_, const StringView name_) {
			const auto res = parse(source_, entry_);
			ASSERT_FALSE(res.has_value()) << source_;
			ASSERT_EQ(res.error().size(), 1uz) << source_;
			const auto& d = res.error().front();
			EXPECT_EQ(d.code()->key, key_) << d.message();
			const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.primary());
			ASSERT_NE(primary, nullptr) << source_;
			EXPECT_EQ(primary->begin, source_.find(name_)) << source_;
		}

		void expectReconvergence(ref<const SpirvText> out_, const bool needed_, const StringView source_) {
			const auto count = needed_ ? 1uz : 0uz;
			EXPECT_EQ(out_.result.maximalReconvergence, needed_) << source_;
			EXPECT_EQ(countOf(out_.text, " MaximallyReconvergesKHR\n"), count) << source_ << out_.text;
			EXPECT_EQ(countOf(out_.text, "OpExtension \"SPV_KHR_maximal_reconvergence\"\n"), count) << source_ << out_.text;
		}

		String buildReconverging(const StringView source_) {
			const auto mod = parse(source_);
			if (not mod.has_value()) {
				ADD_FAILURE() << source_ << mod.error().front().message();
				return {};
			}

			auto out = spirvAt(*mod, Tier::eBuild);
			EXPECT_TRUE(out.diagnostics.empty()) << source_ << out.diagnostics.front().message();
			EXPECT_TRUE(spirv::validate(out.result.words, "M").empty()) << out.text;
			expectReconvergence(out, true, source_);
			return std::move(out.text);
		}

		Vector<String> blocksOf(const StringView text_, const StringView instruction_) {
			Vector<String> blocks {};
			const auto needle = " = " + String { instruction_ } + " ";
			for (auto at = text_.find(needle); at != StringView::npos; at = text_.find(needle, at + 1uz)) {
				const auto label = text_.rfind(" = OpLabel\n", at);
				const auto begin = text_.rfind('\n', label) + 1uz;
				blocks.emplace_back(text_.substr(begin, label - begin));
			}
			return blocks;
		}

		bool behindBranch(const StringView text_, const StringView block_) {
			constexpr auto branch = StringView { "OpBranchConditional " };
			for (auto at = text_.find(branch); at != StringView::npos; at = text_.find(branch, at + 1uz)) {
				/* condition, true label, false label */
				std::istringstream line { std::string { text_.substr(at, text_.find('\n', at) - at) } };
				std::string opcode {}, condition {}, onTrue {}, onFalse {};
				line >> opcode >> condition >> onTrue >> onFalse;
				if (StringView { onTrue } != block_ && StringView { onFalse } != block_) {
					continue;
				}

				const auto other = String { StringView { onTrue } == block_ ? onFalse : onTrue };
				const auto begin = text_.find(other + " = OpLabel\n");
				const auto end = text_.find(" = OpLabel\n", begin + other.size() + 1uz);
				const auto arm = String { text_.substr(begin, end - begin) };
				if (not arm.contains("OpBranch " + String { block_ } + "\n")) {
					return true;
				}
			}
			return false;
		}
	}
}
