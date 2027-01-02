#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "Commands.hpp"

#include "ReadCommands.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Editor.UI.Main;
import Engine.Cli;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct StatusArgs {
		cli::Format format = cli::Format::eText;
	};

	struct HelpArgs {
		Optional<Utf8String> command;
		cli::Format format = cli::Format::eText;
	};

	constexpr auto statusCommand = cli::command<StatusArgs>(
		"status",
		"Shows the editor this client talks to.",
		cli::option<&StatusArgs::format>("format", "Output format.", cli::formats)
	);

	constexpr auto helpCommand = cli::command<HelpArgs>(
		"help",
		"Lists the commands, or describes one.",
		cli::positional<&HelpArgs::command>("command", "Command to describe."),
		cli::option<&HelpArgs::format>("format", "Output format.", cli::formats)
	);

	[[nodiscard]] StringView playState();

	Result<cli::Outcome, diag::Diagnostic> runStatus(
		ref<const StatusArgs> args_,
		ref<CommandOutput> out_,
		ref<const CommandContext> context_
	);

	Result<cli::Outcome, diag::Diagnostic> runHelp(
		ref<const HelpArgs> args_,
		ref<CommandOutput> out_,
		ref<const CommandContext> context_
	);
}

void hg::editor::agent::registerCommands(ref<CommandRegistry> registry_) {
	registry_.add<statusCommand, &runStatus>(PermissionLevel::eRead);
	registry_.add<helpCommand, &runHelp>(PermissionLevel::eRead, false);
	registerFindCommand(registry_);
	registerTreeCommand(registry_);
	registerSelectionCommand(registry_);
	registerDescribeCommand(registry_);
	registerRefsFromCommand(registry_);
	registerRefsToCommand(registry_);
	registerValidateCommand(registry_);
	registerProblemsCommand(registry_);
	registerFixListCommand(registry_);
	registerSettingsListCommand(registry_);
	registerLogCommand(registry_);
}

/**/

namespace {
	StringView playState() {

		const auto ui = editor::EditorUI::getEditorUI();
		if (not ui.has_value()) {
			return "unknown";
		}

		const auto instance = ui->getEditorModel().scene.instance.value();
		const auto* const universe = std::get_if<nmpt<engine::core::Universe>>(&instance);
		if (universe == nullptr || *universe == nullptr) {
			return "unknown";
		}

		return (*universe)->isSimulating() ? "playing" : "editing";
	}

	Result<cli::Outcome, diag::Diagnostic> runStatus(
		ref<const StatusArgs>,
		ref<CommandOutput> out_,
		ref<const CommandContext> context_
	) {
		const auto version = std::format("{}", protocolVersion);

		out_.setColumns({ "field", "value" });
		out_.addRow({ "project root", context_.projectRoot });
		out_.addRow({ "state", playState() });
		out_.addRow({ "protocol version", version });
		out_.addRow({ "client", context_.clientName });
		return cli::Outcome::eOk;
	}

	Result<cli::Outcome, diag::Diagnostic> runHelp(
		ref<const HelpArgs> args_,
		ref<CommandOutput> out_,
		ref<const CommandContext> context_
	) {
		if (not args_.command.has_value()) {
			out_.setColumns({ "command", "help" });
			for (const auto& entry : context_.commands) {
				out_.addRow({ entry.name, entry.help });
			}
			return cli::Outcome::eOk;
		}

		const auto name = toByteString(*args_.command);
		const auto entry = std::ranges::find(context_.commands, StringView { name }, &CommandEntry::name);
		if (entry == context_.commands.end()) {
			/* not echoed: the name is client input */
			return diag::Diagnostic::error(cli::codes::cli("unknown-command"), "help knows no command of this name");
		}

		/* one row per line: a cell holds no line break */
		out_.setColumns({ "usage" });
		for (const auto line : std::views::split(StringView { entry->usage }, '\n')) {
			out_.addRow({ StringView { line } });
		}
		return cli::Outcome::eOk;
	}
}
