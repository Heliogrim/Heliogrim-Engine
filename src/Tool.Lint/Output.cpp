module;

#include <cstdio>

module Tool.Lint;

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

import :Output;

using namespace hg::tool::lint;
using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

OutputPath hg::tool::lint::standardOutput() {
	return { {}, true };
}

Result<Outcome, diag::Diagnostic> hg::tool::lint::emit(
	ref<const OutputPath> path_,
	ref<const Streams> streams_,
	const StringView text_,
	const Outcome outcome_
) {
	auto output = Output::open(path_, streams_);
	if (not output.has_value()) {
		return Unexpected<diag::Diagnostic> { output.error() };
	}

	return output->write(text_)
		.and_then([&output] { return output->finish(); })
		.transform([outcome_] { return outcome_; });
}

void hg::tool::lint::printError(ref<const diag::Diagnostic> diagnostic_, ref<const Streams> streams_) {
	std::fputs(diag::render(diagnostic_).c_str(), streams_.err);
}
