#include <filesystem>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "CommandRegistry.hpp"

#include "CleanText.hpp"

import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine::cli;
using namespace hg::engine::diag;
using namespace hg;

namespace {
	/* the build check searches binaries for this text; only this bundle may hold it */
	constexpr StringView editorOnlyMarker = "heliogrim-editor-agent-interface:editor-only";

	constexpr auto exitFailure = 1;
	constexpr auto exitBadUsage = 2;

	struct ConnectArgs {
		Optional<Utf8String> name;
	};

	constexpr auto connectCommand = command<ConnectArgs>(
		"connect",
		"Asks the user to let this client read the project.",
		option<&ConnectArgs::name>("name", "Name the user is asked about.")
	);

	void appendDiagnostic(ref<String> out_, ref<const Diagnostic> diagnostic_);
}

CommandRegistry::CommandRegistry(SafePoint safePoint_, String projectRoot_) :
	_safePoint(std::move(safePoint_)),
	_entries(),
	_projectRoot(std::move(projectRoot_)) {
	/* listed for help only: the endpoint answers the request itself */
	_entries.emplace_back(
		connectCommand.name,
		connectCommand.help,
		helpText(programName, connectCommand),
		helpEntries(connectCommand),
		PermissionLevel::eRead,
		false,
		[](std::span<const StringView>, ref<const SafePoint>, ref<const CommandContext>) {
			return RunResult { exitFailure, {}, "connect is not run inside a session\n" };
		}
	);
}

std::span<const CommandEntry> CommandRegistry::entries() const& noexcept {
	return _entries;
}

Result<String, RunResult> CommandRegistry::parseConnect(const std::span<const StringView> arguments_) {

	if (wantsHelp(arguments_)) {
		return Unexpected<RunResult> { RunResult { 0, helpText(programName, connectCommand), {} } };
	}

	const auto parsed = parse(connectCommand, arguments_);
	if (not parsed.has_value()) {
		return Unexpected<RunResult> { rejected(parsed.error(), connectCommand.name) };
	}

	const auto& name = parsed->args().name;
	return name.has_value() ? toByteString(*name) : String {};
}

RunResult CommandRegistry::run(
	const PermissionLevel granted_,
	const std::span<const StringView> tokens_,
	const StringView clientName_
) const {

	if (tokens_.empty() || tokens_.front() == "--help" || tokens_.front() == "-h") {
		Vector<CommandInfo> commands {};
		for (const auto& entry : _entries) {
			commands.emplace_back(entry.name, entry.help);
		}
		auto help = helpText(programName, std::span<const CommandInfo> { commands });
		help += '\n';
		help += editorOnlyMarker;
		help += '\n';
		return RunResult { 0, std::move(help), {} };
	}

	const auto entry = std::ranges::find(_entries, tokens_.front(), &CommandEntry::name);
	if (entry == _entries.end()) {
		auto result = RunResult { exitBadUsage, {}, {} };
		appendDiagnostic(
			result.err,
			Diagnostic::error(
				hg::engine::cli::codes::cli("unknown-command"),
				std::format("unknown command '{}'", cleanText(tokens_.front()))
			)
		);
		return result;
	}

	const auto arguments = tokens_.subspan(1);
	if (wantsHelp(arguments)) {
		return RunResult { 0, entry->usage, {} };
	}

	if (entry->level > granted_) {
		auto result = RunResult { exitFailure, {}, {} };
		appendDiagnostic(
			result.err,
			Diagnostic::error(
				hg::editor::agent::codes::agt("level-refused"),
				std::format("'{}' needs a higher permission level", entry->name)
			)
		);
		return result;
	}

	const auto direct = SafePoint { [](ref<const std::function<void()>> closure_) { closure_(); } };
	const auto context = CommandContext { _entries, clientName_, _projectRoot };
	return entry->invoke(arguments, entry->needsSafePoint ? _safePoint : direct, context);
}

RunResult CommandRegistry::rejected(ref<const Diagnostic> diagnostic_, const StringView command_) {
	auto result = RunResult { exitBadUsage, {}, {} };
	appendDiagnostic(result.err, diagnostic_);
	std::format_to(std::back_inserter(result.err), "Try '{} {} --help'.\n", programName, command_);
	return result;
}

RunResult CommandRegistry::finished(
	ref<const Opt<Result<Outcome, Diagnostic>>> outcome_,
	const std::span<const Diagnostic> warnings_,
	ref<const CommandOutput> output_,
	const bool json_
) {

	auto result = RunResult {};
	for (const auto& warning : warnings_) {
		appendDiagnostic(result.err, warning);
	}

	if (not outcome_.has_value()) {
		result.exit = exitFailure;
		appendDiagnostic(
			result.err,
			Diagnostic::error(hg::editor::agent::codes::agt("not-run"), "the editor did not reach a safe point")
		);

	} else if (not outcome_->has_value()) {
		const auto unknownName = outcome_->error().code() == &hg::engine::cli::codes::cli("unknown-command");
		result.exit = unknownName ? exitBadUsage : exitFailure;
		appendDiagnostic(result.err, outcome_->error());

	} else {
		result.exit = **outcome_ == Outcome::eOk ? 0 : exitFailure;
		result.out = json_ ? output_.toJson() : output_.toText();
	}
	return result;
}

/**/

namespace {
	void appendDiagnostic(ref<String> out_, ref<const Diagnostic> diagnostic_) {
		out_ += render(diagnostic_);
		if (not out_.ends_with('\n')) {
			out_ += '\n';
		}
	}
}
