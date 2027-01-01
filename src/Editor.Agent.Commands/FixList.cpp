#include <Engine.Common/GuidFormat.hpp>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "ObjectDiagnostics.hpp"
#include "ReadCommands.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct FixListArgs {
		Utf8String id;
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto fixListCommand = cli::command<FixListArgs>(
		"fix-list",
		"Lists the fixes of the diagnostics of one object. No fix is applied.",
		cli::positional<&FixListArgs::id>("id", "Id of the actor, component, asset or level."),
		cli::option<&FixListArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&FixListArgs::after>("after", "Cursor of the previous page."),
		cli::option<&FixListArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runFixList(ref<const FixListArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerFixListCommand(ref<CommandRegistry> registry_) {
	registry_.add<fixListCommand, &runFixList>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runFixList(ref<const FixListArgs> args_, ref<CommandOutput> out_) {

		const auto guid = try_decode_guid4228(toByteString(args_.id));
		if (not guid.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "fix-list takes an id in guid form");
		}

		const auto content = readLoadedContent();
		if (not content.has_value()) {
			return Unexpected<diag::Diagnostic> { content.error() };
		}

		const auto report = collectDiagnosticsOf(*content, encodeGuid4228(*guid));
		if (not report.has_value()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "no loaded object or level has this id");
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		writeFixes(out_, report->entries, after, args_.limit);
		return cli::Outcome::eOk;
	}
}
