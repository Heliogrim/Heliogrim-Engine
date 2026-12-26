module;

#include <algorithm>
#include <span>
#include <tuple>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;
import :IncludeRules;
import :TextRules;
import :WordRules;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	constexpr RuleInfo infos[] {
		{ "trailing-whitespace", "blanks before the line end", true, true },
		{ "final-newline", "the file ends without a newline", true, true },
		{ "space-indentation", "indentation uses spaces", true, false },
		{ "specifier-order", "the order is `inline constexpr static`", true, true },
		{ "guard-blank-line", "no blank line after a guard block", true, true },
		{ "else-blank-line", "no blank line before `} else`", true, true },
		{ "include-order", "includes and imports are not sorted and grouped", true, true },
		{ "anonymous-namespace-line", "nested and anonymous namespace opened on one line", true, false },
		{ "alias-after-using", "namespace alias above a `using namespace`", true, false },
		{ "constant-prefix", "constant with a `k` prefix", true, false },
		{ "detail-namespace", "namespace with a `_detail` suffix", true, false },
		{ "void-pointer", "untyped pointer", true, false },
		{ "raw-pointer", "`T*` instead of `ptr<T>`", true, false },
		{ "cref", "`cref<T>` instead of `ref<const T>`", true, false },
		{ "ordered-container", "standard associative container", true, false },
		{ "module-identifier", "variable or parameter named `module`", true, false },
		{ "cassert", "`<cassert>` instead of the engine asserts", true, false },
		{ "partition-order", "partition exports are not alphabetical", true, false },
		{ "const-parameter", "by-value parameter without `const`", false, false }
	};

	[[nodiscard]] Context makeContext(ref<const Source> source_);
}

std::span<const RuleInfo> hg::tool::lint::rules() noexcept {
	return infos;
}

Vector<Finding> hg::tool::lint::check(ref<const Source> source_, const bool all_) {
	auto context = makeContext(source_);

	checkLines(context);
	checkDirectives(context);
	checkIncludes(context);
	checkWords(context);
	checkPartitions(context);

	auto result = std::move(context.findings);
	if (not all_) {
		std::erase_if(
			result,
			[](ref<const Finding> finding_) { return not std::ranges::find(infos, finding_.rule, &RuleInfo::id)->byDefault; }
		);
	}

	std::ranges::sort(
		result,
		[](ref<const Finding> lhs_, ref<const Finding> rhs_) {
			return std::tie(lhs_.line, lhs_.column, lhs_.rule) < std::tie(rhs_.line, rhs_.column, rhs_.rule);
		}
	);

	return result;
}

/**/

namespace {
	Context makeContext(ref<const Source> source_) {
		auto result = Context { source_, {}, {}, {} };
		for (ref<const Token> token : source_.tokens()) {
			if (token.kind != TokenKind::eComment && token.kind != TokenKind::eDirective) {
				result.code.push_back(token);
			}
		}

		result.partners.resize(result.code.size(), npos);
		Vector<size_t> open[3] {};
		for (auto i = size_t { 0 }; i < result.code.size(); ++i) {
			const auto text = result.code[i].text;
			if (text.size() != 1) {
				continue;
			}

			if (const auto kind = StringView { "([{" }.find(text[0]); kind != npos) {
				open[kind].push_back(i);

			} else if (const auto closing = StringView { ")]}" }.find(text[0]); closing != npos && not open[closing].empty()) {
				result.partners[i] = open[closing].back();
				result.partners[open[closing].back()] = i;
				open[closing].pop_back();
			}
		}

		return result;
	}
}
