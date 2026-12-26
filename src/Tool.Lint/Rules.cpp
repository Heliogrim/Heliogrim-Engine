module;

#include <algorithm>
#include <format>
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
		{ "const-parameter", "by-value parameter without `const`", false, false },
		{ "nolint-reason", "`NOLINT(rule)` without `: reason`", true, false },
		{ "nolint-unused", "`NOLINT(rule)` without such a finding", true, false }
	};

	[[nodiscard]] Context makeContext(ref<const Source> source_);

	/* the last line which the comment at index_ covers: its own, or the next line of code if it stands alone above it */
	[[nodiscard]] u32 coveredLine(ref<const Source> source_, const size_t index_);

	/* no fix may part the comment from the line below which it covers */
	void keepAttached(
		ref<const Source> source_,
		ref<const Token> comment_,
		const u32 covered_,
		ref<Vector<Finding>> found_,
		ref<Vector<bool>> allowed_
	);

	/* drops the findings which a `NOLINT(rule): reason` on their lines allows and reports the comments which are wrong */
	void applySuppressions(ref<Context> context_);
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
	// before the rules which are off by default go, so a comment for one of them is never unused
	applySuppressions(context);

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

	u32 coveredLine(ref<const Source> source_, const size_t index_) {
		ref<const Vector<Token>> tokens = source_.tokens();
		const auto first = tokens[index_].line;
		if (not isBlankLine(source_.line(first).substr(0, tokens[index_].column - 1))) {
			return first;
		}

		auto end = first;
		for (auto i = index_; i < tokens.size(); ++i) {
			// a blank line separates the comment from the code
			if (tokens[i].line > end + 1) {
				return first;
			}

			if (tokens[i].kind != TokenKind::eComment) {
				return tokens[i].line;
			}

			end = tokens[i].line + static_cast<u32>(std::ranges::count(tokens[i].text, '\n'));
		}

		return first;
	}

	void keepAttached(
		ref<const Source> source_,
		ref<const Token> comment_,
		const u32 covered_,
		ref<Vector<Finding>> found_,
		ref<Vector<bool>> allowed_
	) {
		const auto line = source_.line(covered_);
		for (auto i = size_t { 0 }; i < found_.size(); ++i) {
			auto& [rule, at, column, message, fix, lastLine] = found_[i];
			if (not fix.has_value() || fix->offset != offsetOf(source_, line)) {
				continue;
			}

			if (rule == "include-order" && not fix->replacement.starts_with(line)) {
				fix.reset();

			} else if (rule == "else-blank-line") {
				// the blank line belongs above the comment
				allowed_[i] = isBlankLine(source_.line(comment_.line - 1));
				fix->offset = offsetOf(source_, source_.line(comment_.line));
			}
		}
	}

	void applySuppressions(ref<Context> context_) {
		auto found = std::move(context_.findings);
		auto allowed = Vector<bool>(found.size(), false);
		context_.findings = {};
		ref<const Vector<Token>> tokens = context_.source.tokens();
		for (auto index = size_t { 0 }; index < tokens.size(); ++index) {
			ref<const Token> token = tokens[index];
			const auto suppression = token.kind == TokenKind::eComment ? toSuppression(token.text) : Opt<Suppression> {};
			if (not suppression.has_value()) {
				continue;
			}

			const auto last = coveredLine(context_.source, index);
			if (last > token.line) {
				keepAttached(context_.source, token, last, found, allowed);
			}


			// names of other tools, like the checks of clang-tidy, are not ours to judge
			auto ours = false;
			for (const auto name : suppression->names) {
				if (std::ranges::find(infos, name, &RuleInfo::id) == std::ranges::end(infos)) {
					continue;
				}

				ours = true;
				auto used = false;
				for (auto i = size_t { 0 }; i < found.size(); ++i) {
					if (found[i].rule == name && found[i].line <= last && token.line <= found[i].lastLine) {
						allowed[i] = true;
						used = true;
					}
				}

				if (not used) {
					context_.report("nolint-unused", token);
					context_.findings.back().message = std::format("`NOLINT({})` without such a finding", name).c_str();
				}
			}

			if (ours && not suppression->hasReason) {
				context_.report("nolint-reason", token);
			}
		}

		for (auto i = size_t { 0 }; i < found.size(); ++i) {
			if (not allowed[i]) {
				context_.findings.push_back(found[i]);
			}
		}
	}
}
