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
}
