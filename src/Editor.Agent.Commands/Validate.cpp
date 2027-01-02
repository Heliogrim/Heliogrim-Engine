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
	struct ValidateArgs {
		Optional<Utf8String> id;
		u32 limit = 50u;
		Optional<Utf8String> after;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto validateCommand = cli::command<ValidateArgs>(
		"validate",
		"Checks one object or level, or all loaded levels when no id is given.",
		cli::positional<&ValidateArgs::id>("id", "Id of the actor, component, asset or level."),
		cli::option<&ValidateArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&ValidateArgs::after>("after", "Cursor of the previous page."),
		cli::option<&ValidateArgs::format>("format", "Output format.", cli::formats)
	);

	Result<cli::Outcome, diag::Diagnostic> runValidate(ref<const ValidateArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerValidateCommand(ref<CommandRegistry> registry_) {
	registry_.add<validateCommand, &runValidate>(PermissionLevel::eRead);
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runValidate(ref<const ValidateArgs> args_, ref<CommandOutput> out_) {

		auto id = Optional<String> {};
		if (args_.id.has_value()) {
			const auto guid = try_decode_guid4228(toByteString(*args_.id));
			if (not guid.has_value()) {
				return diag::Diagnostic::error(codes::agt("not-run"), "validate takes an id in guid form");
			}

			id = encodeGuid4228(*guid);
		}

		auto content = readLoadedContent();
		if (not content.has_value()) {
			return Unexpected<diag::Diagnostic> { content.error() };
		}

		auto report = ObjectReport {};
		if (id.has_value()) {
			auto found = collectDiagnosticsOf(*content, *id);
			if (not found.has_value()) {
				return diag::Diagnostic::error(codes::agt("not-run"), "no loaded object or level has this id");
			}

			report = std::move(*found);

		} else {
			content->assets.clear();
			report.entries = collectDiagnostics(*content);
		}

		const auto after = args_.after.has_value() ? toByteString(*args_.after) : String {};
		writeProblems(out_, std::move(report.entries), after, args_.limit);
		if (report.componentOwner.has_value()) {
			out_.addRow({ "-", "-", "note", "components are checked with their actor" });
		}
		return cli::Outcome::eOk;
	}
}
