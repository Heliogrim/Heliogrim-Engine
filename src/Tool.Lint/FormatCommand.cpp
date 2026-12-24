module;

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

Result<Outcome, diag::Diagnostic> hg::tool::lint::runFormat(ref<const FormatArgs> args_, ref<const Streams> streams_) {
	const auto inputs = readInputs(args_.paths, args_.filesFrom, streams_);
	if (not inputs.has_value()) {
		return Unexpected<diag::Diagnostic> { inputs.error() };
	}

	auto failed = inputs->failed;
	auto changes = String {};
	auto differs = false;
	for (const auto& file : inputs->list.files) {
		const auto source = readSource(file, streams_);
		if (not source.has_value()) {
			printError(source.error(), streams_);
			failed = true;
			continue;
		}

		const auto result = hg::tool::lint::format(*source);
		if (not result.has_value()) {
			printError(result.error(), streams_);
			failed = true;
			continue;
		}

		if (StringView { *result } == source->text()) {
			continue;
		}

		if (not args_.write) {
			differs = true;
			changes += toChanges(file.shown, source->text(), *result);
			continue;
		}

		const auto written = replaceFile(file.path, *result, source->text());
		if (not written.has_value()) {
			printError(written.error(), streams_);
			failed = true;
		}
	}

	const auto outcome = failed || differs ? Outcome::eFindings : Outcome::eOk;
	return emit(standardOutput(), streams_, changes, outcome);
}
