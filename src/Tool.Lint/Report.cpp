module;

#include <algorithm>
#include <format>
#include <iterator>
#include <span>

module Tool.Lint;

import Engine.Common;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	struct RuleCount {
		StringView rule;
		u32 count = 0;
	};

	/* one entry per rule with findings, in the order of `rules()` */
	[[nodiscard]] Vector<RuleCount> countByRule(const std::span<const FileFinding> findings_);

	void appendQuoted(ref<String> out_, const StringView text_);
}

String hg::tool::lint::toText(const std::span<const FileFinding> findings_) {
	auto out = String {};
	for (const auto& [path, finding, text] : findings_) {
		std::format_to(
			std::back_inserter(out),
			"{}:{}:{}: {}: {}\n",
			path,
			finding.line,
			finding.column,
			finding.rule,
			finding.message
		);
	}

	return out;
}

String hg::tool::lint::toCountsLine(const std::span<const FileFinding> findings_) {
	auto out = std::format("{} findings", findings_.size());
	auto separator = StringView { ": " };
	for (const auto& [rule, count] : countByRule(findings_)) {
		std::format_to(std::back_inserter(out), "{}{} {}", separator, rule, count);
		separator = ", ";
	}

	out += '\n';
	return out;
}

String hg::tool::lint::toJson(const std::span<const FileFinding> findings_) {
	auto out = String { "[" };
	auto separator = StringView { "\n" };
	for (const auto& [path, finding, text] : findings_) {
		out += separator;
		out += "{\"path\":";
		appendQuoted(out, path);
		std::format_to(std::back_inserter(out), ",\"line\":{},\"column\":{},\"rule\":", finding.line, finding.column);
		appendQuoted(out, finding.rule);
		out += ",\"message\":";
		appendQuoted(out, finding.message);
		std::format_to(std::back_inserter(out), ",\"fixable\":{}}}", finding.fix.has_value());
		separator = ",\n";
	}

	out += findings_.empty() ? "]\n" : "\n]\n";
	return out;
}

/**/

namespace {
	Vector<RuleCount> countByRule(const std::span<const FileFinding> findings_) {
		auto counts = Vector<RuleCount> {};
		for (const auto& rule : rules()) {
			const auto count = std::ranges::count_if(
				findings_,
				[&rule](ref<const FileFinding> entry_) { return entry_.finding.rule == rule.id; }
			);
			if (count > 0) {
				counts.push_back(RuleCount { rule.id, static_cast<u32>(count) });
			}
		}

		return counts;
	}

	void appendQuoted(ref<String> out_, const StringView text_) {
		out_ += '"';
		for (const auto unit : text_) {
			if (unit == '"' || unit == '\\') {
				out_ += '\\';
				out_ += unit;

			} else if (static_cast<u8>(unit) < 0x20) {
				std::format_to(std::back_inserter(out_), "\\u{:04x}", static_cast<u8>(unit));

			} else {
				out_ += unit;
			}
		}
		out_ += '"';
	}
}
