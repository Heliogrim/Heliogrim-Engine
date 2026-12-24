module;

#include <format>
#include <iterator>

module Tool.Lint;

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

import :Output;

using namespace hg::tool::lint;
using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

Result<Outcome, diag::Diagnostic> hg::tool::lint::runRules(ref<const RulesArgs>, ref<const Streams> streams_) {
	auto text = String {};
	for (const auto& rule : rules()) {
		std::format_to(
			std::back_inserter(text),
			"{}\t{}{}{}\n",
			rule.id,
			rule.summary,
			rule.byDefault ? "" : " (only with --all)",
			rule.fixable ? " (fixable)" : ""
		);
	}

	return emit(standardOutput(), streams_, text, Outcome::eOk);
}
