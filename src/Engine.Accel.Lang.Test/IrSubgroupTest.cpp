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
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Result<Module, Diagnostics> parse(StringView source_, EntryKind entry_ = EntryKind::eCompute) {
			return parseModule("M", source_, entry_, ModuleResolver { noIncludes });
		}

		[[nodiscard]] size_t countOf(StringView text_, StringView needle_) {
			auto count = 0uz;
			for (auto at = text_.find(needle_); at != StringView::npos; at = text_.find(needle_, at + 1uz)) {
				++count;
			}
			return count;
		}

		constexpr auto bufferDecl =
			"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n";

		[[nodiscard]] String kernel(StringView body_, StringView functions_ = "") {
			return String { bufferDecl } + String { functions_ } + "@compute (local_size = [64, 1, 1])\nfn main() {\n" +
				"\tlet i = local_invocation_index;\n\t" + String { body_ } + "\n}\n";
		}

		/* the only error of `source_` has `key_` and its primary span starts at `name_` */
		void expectErrorAt(StringView source_, EntryKind entry_, StringView key_, StringView name_) {
			const auto res = parse(source_, entry_);
			ASSERT_FALSE(res.has_value()) << source_;
			ASSERT_EQ(res.error().size(), 1uz) << source_;
			const auto& d = res.error().front();
			EXPECT_EQ(d.code()->key, key_) << d.message();
			const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.primary());
			ASSERT_NE(primary, nullptr) << source_;
			EXPECT_EQ(primary->begin, source_.find(name_)) << source_;
		}

		struct Operation {
			StringView value;
			StringView capability;
			StringView instruction;
			StringView group {};
			/* ballot instructions in the module */
			size_t ballots = 0uz;
		};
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
}
