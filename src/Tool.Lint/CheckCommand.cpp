module;

#include <cstdio>
#include <filesystem>
#include <utility>

module Tool.Lint;

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

import :Output;

using namespace hg::tool::lint;
using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

namespace {
	struct Checked {
		Vector<FileFinding> findings;
		/* `shown` of every file which was read */
		Vector<String> files;
		bool failed;
	};

	[[nodiscard]] StringView trimmed(const StringView line_) noexcept;

	[[nodiscard]] Checked checkFiles(ref<const Inputs> inputs_, const bool all_, ref<const Streams> streams_);

	[[nodiscard]] Result<Outcome, diag::Diagnostic> writeBaseline(
		ref<const std::filesystem::path> path_,
		ref<const Checked> checked_,
		ref<const Streams> streams_
	);

	/* leaves the findings which the baseline does not allow and returns the closing line */
	[[nodiscard]] String applyBaseline(
		ref<const std::filesystem::path> path_,
		ref<Checked> checked_,
		const bool all_,
		ref<const Streams> streams_
	);

	[[nodiscard]] Result<Outcome, diag::Diagnostic> report(
		ref<const Checked> checked_,
		const Format format_,
		ref<const String> closing_,
		ref<const Streams> streams_
	);
}

Result<Outcome, diag::Diagnostic> hg::tool::lint::runCheck(ref<const CheckArgs> args_, ref<const Streams> streams_) {
	const auto inputs = readInputs(args_.paths, args_.filesFrom, streams_);
	if (not inputs.has_value()) {
		return Unexpected<diag::Diagnostic> { inputs.error() };
	}

	auto checked = checkFiles(*inputs, args_.all, streams_);
	if (args_.writeBaseline) {
		return writeBaseline(*args_.baseline, checked, streams_);
	}

	auto closing = String {};
	if (args_.baseline.has_value()) {
		closing = applyBaseline(*args_.baseline, checked, args_.all, streams_);
	}

	return report(checked, args_.format, closing, streams_);
}

/**/

namespace {
	StringView trimmed(const StringView line_) noexcept {
		constexpr StringView blanks = " \t\r\v\f";
		const auto first = line_.find_first_not_of(blanks);
		return first == StringView::npos ? StringView {} : line_.substr(first, line_.find_last_not_of(blanks) - first + 1);
	}

	Checked checkFiles(ref<const Inputs> inputs_, const bool all_, ref<const Streams> streams_) {
		auto checked = Checked { {}, {}, inputs_.failed };
		for (const auto& file : inputs_.list.files) {
			const auto source = readSource(file, streams_);
			if (not source.has_value()) {
				printError(source.error(), streams_);
				checked.failed = true;
				continue;
			}

			checked.files.push_back(file.shown);
			for (auto& finding : check(*source, all_)) {
				const auto text = trimmed(source->line(finding.line));
				checked.findings.push_back(FileFinding { file.shown, std::move(finding), String { text } });
			}
		}

		return checked;
	}

	Result<Outcome, diag::Diagnostic> writeBaseline(
		ref<const std::filesystem::path> path_,
		ref<const Checked> checked_,
		ref<const Streams> streams_
	) {
		std::fputs(toCountsLine(checked_.findings).c_str(), streams_.err);
		// a file which was not checked would lose its entries
		if (checked_.failed) {
			return Outcome::eFindings;
		}

		// a name which the reader refuses, a file outside the working directory, is not written
		const auto text = toBaselineText(checked_.findings);
		const auto refused = parseBaseline(text).failures;
		for (const auto& failure : refused) {
			printError(failure, streams_);
		}

		if (not refused.empty()) {
			return Outcome::eFindings;
		}

		const auto written = replaceFile(path_, text);
		if (not written.has_value()) {
			return Unexpected<diag::Diagnostic> { written.error() };
		}

		return Outcome::eOk;
	}

	String applyBaseline(
		ref<const std::filesystem::path> path_,
		ref<Checked> checked_,
		const bool all_,
		ref<const Streams> streams_
	) {
		const auto text = readText(InputPath { path_ }, streams_);
		if (not text.has_value()) {
			printError(text.error(), streams_);
			checked_.failed = true;
			return {};
		}

		const auto baseline = parseBaseline(*text);
		checked_.failed |= not baseline.failures.empty();
		for (const auto& failure : baseline.failures) {
			printError(failure, streams_);
		}

		auto comparison = compareBaseline(baseline, checked_.files, std::move(checked_.findings), all_);
		checked_.findings = std::move(comparison.findings);
		if (comparison.tightenable) {
			return "the baseline can be tightened, see --write-baseline\n";
		}

		return {};
	}

	Result<Outcome, diag::Diagnostic> report(
		ref<const Checked> checked_,
		const Format format_,
		ref<const String> closing_,
		ref<const Streams> streams_
	) {
		const auto outcome = checked_.failed || not checked_.findings.empty() ? Outcome::eFindings : Outcome::eOk;
		if (format_ == Format::eJson) {
			std::fputs(toCountsLine(checked_.findings).c_str(), streams_.err);
			std::fputs(closing_.c_str(), streams_.err);
			return emit(standardOutput(), streams_, toJson(checked_.findings), outcome);
		}

		auto text = toText(checked_.findings) + toCountsLine(checked_.findings);
		text += closing_;
		return emit(standardOutput(), streams_, text, outcome);
	}
}
