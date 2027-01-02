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
		void expectReconvergence(ref<const SpirvText> out_, bool needed_, StringView source_);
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

		for (const auto& operation : operations) {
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
			}
		}
	}

	TEST(SubgroupTest, WrongTypesNameTheCall) {
		constexpr std::pair<StringView, StringView> calls[] {
			{ "subgroup_any(1u)", "subgroup_any" },
			{ "subgroup_count(1u)", "subgroup_count" },
			{ "subgroup_ballot(1.0)", "subgroup_ballot" },
			{ "subgroup_elect(true)", "subgroup_elect" }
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
		const auto mod = parse(source);
		ASSERT_TRUE(mod.has_value()) << source << mod.error().front().message();
		const auto out = spirvAt(*mod, Tier::eBuild);
		ASSERT_TRUE(out.diagnostics.empty()) << source << out.diagnostics.front().message();
		EXPECT_TRUE(spirv::validate(out.result.words, "M").empty()) << out.text;
		expectReconvergence(out, true, source);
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
	}
}
