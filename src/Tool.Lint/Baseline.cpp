module;

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <span>
#include <system_error>
#include <tuple>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

module Tool.Lint;

import Engine.Common;
import Engine.Diagnostics;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] auto keyOf(ref<const BaselineEntry> entry_) {
		return std::tie(entry_.path, entry_.rule, entry_.text);
	}

	/* relative, with `/` and in normal form, as `listFiles` shows a file below the working directory */
	[[nodiscard]] bool isBaselinePath(const StringView path_);

	[[nodiscard]] Vector<BaselineEntry> countFiles(const std::span<const FileFinding> findings_);

	[[nodiscard]] u32 countOf(ref<const Vector<BaselineEntry>> entries_, ref<const BaselineEntry> entry_);
}

Baseline hg::tool::lint::parseBaseline(const StringView text_) {
	auto baseline = Baseline {};
	for (const auto& [number, line] : toLines(text_)) {
		const auto first = line.find('\t');
		const auto second = first == StringView::npos ? first : line.find('\t', first + 1);
		// the text can have tabs of its own
		const auto third = second == StringView::npos ? second : line.find('\t', second + 1);
		auto entry = BaselineEntry {};
		auto valid = third != StringView::npos;
		if (valid) {
			const auto digits = line.substr(0, first);
			const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), entry.count);
			entry.rule = line.substr(first + 1, second - first - 1);
			entry.path = line.substr(second + 1, third - second - 1);
			entry.text = line.substr(third + 1);
			valid = error == std::errc {} && stop == digits.data() + digits.size() &&
				std::ranges::any_of(rules(), [&entry](ref<const RuleInfo> rule_) { return rule_.id == entry.rule; }) &&
				isBaselinePath(entry.path);
		}

		const auto at = LowerBound(baseline.entries, keyOf(entry), {}, keyOf);
		if (not valid || (at != baseline.entries.end() && keyOf(*at) == keyOf(entry))) {
			baseline.failures.push_back(
				diag::Diagnostic::error(
					codes::lint("malformed-baseline"),
					std::format(
						"line {} of the baseline is not `<count> <rule> <relative path> <text>` with a known rule, or repeats one",
						number
					)
				)
			);
			continue;
		}

		baseline.entries.insert(at, std::move(entry));
	}

	return baseline;
}

String hg::tool::lint::toBaselineText(const std::span<const FileFinding> findings_) {
	auto out = String {};
	for (const auto& [path, rule, text, count] : countFiles(findings_)) {
		std::format_to(std::back_inserter(out), "{}\t{}\t{}\t{}\n", count, rule, path, text);
	}

	return out;
}

Comparison hg::tool::lint::compareBaseline(
	ref<const Baseline> baseline_,
	const std::span<const String> checked_,
	Vector<FileFinding> findings_,
	const bool all_
) {
	const auto ran = [all_](const StringView id_) {
		return std::ranges::any_of(
			rules(),
			[=](ref<const RuleInfo> rule_) { return rule_.id == id_ && (all_ || rule_.byDefault); }
		);
	};
	const auto found = countFiles(findings_);

	// shortcut: entries of files which were not checked, deleted ones too, are never called stale
	auto comparison = Comparison {};
	comparison.tightenable = std::ranges::any_of(
		baseline_.entries,
		[&](ref<const BaselineEntry> allowed_) {
			return ran(allowed_.rule) && std::ranges::binary_search(checked_, allowed_.path) &&
				countOf(found, allowed_) < allowed_.count;
		}
	);

	for (auto& [path, finding, text] : findings_) {
		const auto key = BaselineEntry { path, String { finding.rule }, text };
		const auto count = countOf(found, key);
		const auto allowed = countOf(baseline_.entries, key);
		if (count > allowed) {
			if (allowed > 0) {
				std::format_to(std::back_inserter(finding.message), " ({} such lines found, {} allowed)", count, allowed);
			}

			comparison.findings.push_back(FileFinding { std::move(path), std::move(finding), std::move(text) });
		}
	}

	return comparison;
}

/**/

namespace {
	bool isBaselinePath(const StringView path_) {
		const auto utf8 = fromByteString(path_);
		const auto path = utf8.has_value() ? pathFromUtf8(*utf8) : decltype(pathFromUtf8(*utf8)) {};
		if (not path.has_value() || path->empty() || path->has_root_path() || *path->begin() == ".." ||
			path_.contains('\\')) {
			return false;
		}

		const auto normal = toUtf8(path->lexically_normal());
		return normal.has_value() && toByteString(*normal) == path_;
	}

	Vector<BaselineEntry> countFiles(const std::span<const FileFinding> findings_) {
		auto entries = Vector<BaselineEntry> {};
		entries.reserve(findings_.size());
		for (const auto& [path, finding, text] : findings_) {
			entries.push_back(BaselineEntry { path, String { finding.rule }, text, 1 });
		}

		std::ranges::sort(entries, {}, keyOf);

		auto counts = Vector<BaselineEntry> {};
		for (auto& entry : entries) {
			if (not counts.empty() && keyOf(counts.back()) == keyOf(entry)) {
				++counts.back().count;

			} else {
				counts.push_back(std::move(entry));
			}
		}

		return counts;
	}

	u32 countOf(ref<const Vector<BaselineEntry>> entries_, ref<const BaselineEntry> entry_) {
		const auto at = LowerBound(entries_, keyOf(entry_), {}, keyOf);
		return at != entries_.end() && keyOf(*at) == keyOf(entry_) ? at->count : 0;
	}
}
