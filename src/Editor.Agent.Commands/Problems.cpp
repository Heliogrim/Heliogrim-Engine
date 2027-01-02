#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "ObjectDiagnostics.hpp"
#include "ReadCommands.hpp"

import Editor.Agent;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct ProblemsArgs {
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto problemsCommand = cli::command<ProblemsArgs>(
		"problems",
		"Checks all loaded levels and assets.",
		cli::option<&ProblemsArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&ProblemsArgs::after>("after", "Cursor of the previous page."),
		cli::option<&ProblemsArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runProblems(ref<const ProblemsArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerProblemsCommand(ref<CommandRegistry> registry_) {
	registry_.add<problemsCommand, &runProblems>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runProblems(ref<const ProblemsArgs> args_, ref<CommandOutput> out_) {

		const auto content = readLoadedContent();
		if (not content.has_value()) {
			return Unexpected<diag::Diagnostic> { content.error() };
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		writeProblems(out_, collectDiagnostics(*content), after, args_.limit);
		out_.addRow({ "-", "-", "note", "computed per call, not stored" });
		return cli::Outcome::eOk;
	}
}
