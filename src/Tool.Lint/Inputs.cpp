module;

#include <cstdio>
#include <filesystem>
#include <format>
#include <span>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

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
	constexpr auto maxBytes = u64 { 64 } << 20;

	[[nodiscard]] Result<Vector<std::filesystem::path>, diag::Diagnostic> readList(
		ref<const InputPath> path_,
		ref<const Streams> streams_,
		ref<Vector<diag::Diagnostic>> failures_
	);
}

bool hg::tool::lint::reportMissingInput(const std::span<const StringView> tokens_, ref<const Streams> streams_) {
	// a handler cannot report bad usage, and no condition of a parameter can say "one of both"
	if (tokens_.empty()) {
		return false;
	}

	const auto rest = tokens_.subspan(1);
	const auto lacksInput = [](const auto& parsed_) {
		return parsed_.has_value() && parsed_->args().paths.empty() && not parsed_->args().filesFrom.has_value();
	};

	if (not (
		(tokens_.front() == "check" && lacksInput(parse(checkCommand, rest))) ||
		(tokens_.front() == "format" && lacksInput(parse(formatCommand, rest)))
	)) {
		return false;
	}

	const auto message = std::format("{} needs paths or --files-from", tokens_.front());
	printError(diag::Diagnostic::error(cli::codes::cli("missing-argument"), message), streams_);
	const auto help = std::format("Try 'Heliogrim-Tool.Linter {} --help'.\n", tokens_.front());
	std::fputs(help.c_str(), streams_.err);
	return true;
}

Result<Inputs, diag::Diagnostic> hg::tool::lint::readInputs(
	const std::span<const std::filesystem::path> paths_,
	ref<const Optional<InputPath>> filesFrom_,
	ref<const Streams> streams_
) {
	auto listed = Vector<std::filesystem::path> {};
	auto lineFailures = Vector<diag::Diagnostic> {};
	if (filesFrom_.has_value()) {
		auto read = readList(*filesFrom_, streams_, lineFailures);
		if (not read.has_value()) {
			return Unexpected<diag::Diagnostic> { read.error() };
		}

		listed = std::move(*read);
	}

	/**/

	auto list = listFiles(paths_, listed);
	auto failed = not list.failures.empty() || not lineFailures.empty();
	for (const auto& failure : lineFailures) {
		printError(failure, streams_);
	}

	for (const auto& failure : list.failures) {
		printError(failure, streams_);
	}

	if (list.missing != 0) {
		const auto count = std::format("{} listed path(s) do not exist", list.missing);
		if (list.missing == listed.size()) {
			const auto message = count +
				", no path of the list is there: paths are relative to the working directory, and git leaves "
				"deleted files out with --diff-filter=d";
			printError(diag::Diagnostic::error(hg::tool::lint::codes::lint("missing-path"), message), streams_);
			failed = true;

		} else {
			std::fputs(std::format("{} and were skipped\n", count).c_str(), streams_.err);
		}
	}

	return Inputs { std::move(list), failed };
}

Result<Source, diag::Diagnostic> hg::tool::lint::readSource(ref<const SourceFile> file_, ref<const Streams> streams_) {
	auto text = readText(InputPath { file_.path }, streams_);
	if (not text.has_value()) {
		return Unexpected<diag::Diagnostic> { text.error() };
	}

	return Source::parse(file_.shown, *text);
}

Result<String, diag::Diagnostic> hg::tool::lint::readText(ref<const InputPath> path_, ref<const Streams> streams_) {
	auto input = Input::open(path_, streams_);
	if (not input.has_value()) {
		return Unexpected<diag::Diagnostic> { input.error() };
	}

	const auto bytes = input->readAll(maxBytes);
	if (not bytes.has_value()) {
		return Unexpected<diag::Diagnostic> { bytes.error() };
	}

	return String { bytes->begin(), bytes->end() };
}

/**/

namespace {
	Result<Vector<std::filesystem::path>, diag::Diagnostic> readList(
		ref<const InputPath> path_,
		ref<const Streams> streams_,
		ref<Vector<diag::Diagnostic>> failures_
	) {
		const auto text = readText(path_, streams_);
		if (not text.has_value()) {
			return Unexpected<diag::Diagnostic> { text.error() };
		}

		// such a list would be read as one line, or cut at the first name
		if (text->find('\0') != String::npos) {
			failures_.push_back(
				diag::Diagnostic::error(
					hg::tool::lint::codes::lint("invalid-path"),
					"the file list holds a zero byte, separate paths by line ends, not by zero bytes"
				)
			);
			return Vector<std::filesystem::path> {};
		}

		auto paths = Vector<std::filesystem::path> {};
		for (const auto& [number, line] : toLines(*text)) {
			// the line itself is not repeated, it can hold anything
			if (line.starts_with('"')) {
				failures_.push_back(
					diag::Diagnostic::error(
						hg::tool::lint::codes::lint("invalid-path"),
						std::format("line {} of the file list is a quoted path, use git -c core.quotePath=off", number)
					)
				);
				continue;
			}

			const auto utf8 = fromByteString(line);
			auto path = utf8.has_value() ? pathFromUtf8(*utf8) : decltype(pathFromUtf8(*utf8)) {};
			if (not path.has_value()) {
				failures_.push_back(
					diag::Diagnostic::error(
						hg::tool::lint::codes::lint("invalid-path"),
						std::format("line {} of the file list is not a path in UTF-8", number)
					)
				);
				continue;
			}

			paths.push_back(std::move(*path));
		}

		return paths;
	}
}
