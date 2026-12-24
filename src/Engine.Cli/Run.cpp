module;

#include <cstdio>
#include <format>
#include <span>
#include <utility>

module Engine.Cli;

import Engine.Common;
import Engine.Diagnostics;

import :Text;

using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

namespace {
	constexpr auto exitFailure = 1;
	constexpr auto exitBadUsage = 2;

	void printError(const StringView text_, ref<const Streams> streams_);

	[[nodiscard]] Result<void, diag::Diagnostic> writeOutput(const StringView text_, ref<const Streams> streams_);

	[[nodiscard]] int reportFailure(ref<const diag::Diagnostic> diagnostic_, ref<const Streams> streams_);
}

int hg::engine::cli::printHelp(const StringView help_, ref<const Streams> streams_) {
	const auto written = writeOutput(help_, streams_);
	return written.has_value() ? 0 : reportFailure(written.error(), streams_);
}

void hg::engine::cli::printWarnings(const std::span<const diag::Diagnostic> warnings_, ref<const Streams> streams_) {
	for (const auto& warning : warnings_) {
		printError(diag::render(warning), streams_);
	}
}

int hg::engine::cli::rejectUsage(
	ref<const diag::Diagnostic> diagnostic_,
	const StringView program_,
	const StringView command_,
	ref<const Streams> streams_
) {
	printError(diag::render(diagnostic_), streams_);
	printError(
		std::format("Try '{}{}{} --help'.\n", escaped(program_), command_.empty() ? "" : " ", escaped(command_)),
		streams_
	);
	return exitBadUsage;
}

Result<size_t, int> hg::engine::cli::selectCommand(
	const std::span<const StringView> tokens_,
	const StringView program_,
	const std::span<const CommandInfo> commands_,
	ref<const Streams> streams_
) {
	if (tokens_.empty()) {
		printError(helpText(program_, commands_), streams_);
		return Unexpected<int> { exitBadUsage };
	}

	const auto first = tokens_.front();
	auto names = Vector<StringView> {};
	for (size_t i = 0; i < commands_.size(); ++i) {
		if (commands_[i].name == first) {
			return i;
		}

		names.emplace_back(commands_[i].name);
	}

	if (wantsHelp(tokens_)) {
		return Unexpected<int> { printHelp(helpText(program_, commands_), streams_) };
	}

	const auto isOption = first.starts_with('-');
	auto diagnostic = diag::Diagnostic {
		diag::Diagnostic::error(
			isOption ? codes::cli("unknown-option") : codes::cli("unknown-command"),
			std::format("unknown {} `{}`", isOption ? "option" : "command", escaped(first))
		)
	};
	if (const auto hint = isOption ? Opt<StringView> {} : nearest(first, names); hint.has_value()) {
		diagnostic.addNote(std::format("did you mean `{}`?", *hint));
	}
	return Unexpected<int> { rejectUsage(diagnostic, program_, {}, streams_) };
}

int hg::engine::cli::finishCommand(ref<const Result<Outcome, diag::Diagnostic>> result_, ref<const Streams> streams_) {
	if (not result_.has_value()) {
		return reportFailure(result_.error(), streams_);
	}

	return *result_ == Outcome::eOk ? 0 : exitFailure;
}

Vector<StringView> hg::engine::cli::tokensOf(const int argc_, const ptr<ptr<char>> argv_) {
	auto result = Vector<StringView> {};
	for (auto i = 1; i < argc_; ++i) {
		result.emplace_back(argv_[i]);
	}
	return result;
}

/**/

namespace {
	void printError(const StringView text_, ref<const Streams> streams_) {
		// nothing is left to report a failure to
		std::fwrite(text_.data(), 1, text_.size(), streams_.err);
		std::fflush(streams_.err);
	}

	Result<void, diag::Diagnostic> writeOutput(const StringView text_, ref<const Streams> streams_) {
		auto output = Output::open({ {}, true }, streams_);
		if (not output.has_value()) {
			return Unexpected<diag::Diagnostic> { std::move(output).error() };
		}

		if (auto written = output->write(text_); not written.has_value()) {
			return written;
		}

		return output->finish();
	}

	int reportFailure(ref<const diag::Diagnostic> diagnostic_, ref<const Streams> streams_) {
		// the reader went away on purpose
		if (diagnostic_.code() != &codes::cli("output-closed")) {
			printError(diag::render(diagnostic_), streams_);
		}
		return exitFailure;
	}
}
