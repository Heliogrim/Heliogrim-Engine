module;

#include <cstdio>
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
		bool failed;
	};

	[[nodiscard]] Checked checkFiles(ref<const Inputs> inputs_, const bool all_, ref<const Streams> streams_);

	[[nodiscard]] Result<Outcome, diag::Diagnostic> report(
		ref<const Checked> checked_,
		const Format format_,
		ref<const Streams> streams_
	);
}

Result<Outcome, diag::Diagnostic> hg::tool::lint::runCheck(ref<const CheckArgs> args_, ref<const Streams> streams_) {
	const auto inputs = readInputs(args_.paths, args_.filesFrom, streams_);
	if (not inputs.has_value()) {
		return Unexpected<diag::Diagnostic> { inputs.error() };
	}

	const auto checked = checkFiles(*inputs, args_.all, streams_);
	return report(checked, args_.format, streams_);
}

/**/

namespace {
	Checked checkFiles(ref<const Inputs> inputs_, const bool all_, ref<const Streams> streams_) {
		auto checked = Checked { {}, inputs_.failed };
		for (const auto& file : inputs_.list.files) {
			const auto source = readSource(file, streams_);
			if (not source.has_value()) {
				printError(source.error(), streams_);
				checked.failed = true;
				continue;
			}

			for (auto& finding : check(*source, all_)) {
				checked.findings.push_back(FileFinding { file.shown, std::move(finding) });
			}
		}

		return checked;
	}

	Result<Outcome, diag::Diagnostic> report(
		ref<const Checked> checked_,
		const Format format_,
		ref<const Streams> streams_
	) {
		const auto outcome = checked_.failed || not checked_.findings.empty() ? Outcome::eFindings : Outcome::eOk;
		if (format_ == Format::eJson) {
			std::fputs(toCountsLine(checked_.findings).c_str(), streams_.err);
			return emit(standardOutput(), streams_, toJson(checked_.findings), outcome);
		}

		const auto text = toText(checked_.findings) + toCountsLine(checked_.findings);
		return emit(standardOutput(), streams_, text, outcome);
	}
}
