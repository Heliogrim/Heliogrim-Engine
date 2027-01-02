#include <filesystem>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "Log.hpp"

#include "ReadCommands.hpp"
#include "SettingsList.hpp"

import Editor.Agent;
import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	struct LogArgs {
		u32 limit = 50u;
		Optional<LogLevel> level;
		Optional<Utf8String> contains;
		cli::Format format = cli::Format::eText;
	};

	struct LogLine {
		StringView level;
		StringView text;
	};

	constexpr std::size_t readWindow = 256uLL * 1024uLL;

	constexpr std::array<cli::Choice<LogLevel>, 4> levelChoices {
		{
			{ "debug", LogLevel::eDebug },
			{ "info", LogLevel::eInfo },
			{ "warning", LogLevel::eWarn },
			{ "error", LogLevel::eError }
		}
	};

	constexpr auto logCommand = cli::command<LogArgs>(
		"log",
		"Shows the newest lines of the current log file.",
		cli::option<&LogArgs::limit>("limit", "Number of lines.", cli::range(1, 500)),
		cli::option<&LogArgs::level>("level", "Only lines of this level.", levelChoices),
		cli::option<&LogArgs::contains>("contains", "Only lines with this text."),
		cli::option<&LogArgs::format>("format", "Output format.", cli::formats)
	);

	/* The last complete lines within the read window; empty optional when the file cannot be read. */
	[[nodiscard]] Optional<String> readEnd(ref<const std::filesystem::path> file_);

	Result<cli::Outcome, diag::Diagnostic> runLog(ref<const LogArgs> args_, ref<CommandOutput> out_);
}

void hg::editor::agent::registerLogCommand(ref<CommandRegistry> registry_) {
	registry_.add<logCommand, &runLog>(PermissionLevel::eRead, false);
}

Result<cli::Outcome, diag::Diagnostic> hg::editor::agent::writeLog(
	ref<CommandOutput> out_,
	ref<const std::filesystem::path> file_,
	std::span<const String> secrets_,
	ref<const LogQuery> query_
) {
	const auto end = readEnd(file_);
	if (not end.has_value()) {
		return diag::Diagnostic::error(codes::agt("not-run"), "the log file cannot be read");
	}

	auto secrets = Vector<String> {};
	for (const auto& secret : secrets_) {
		auto needle = foldedPath(secret);
		if (not needle.empty()) {
			secrets.push_back(std::move(needle));
		}
	}

	const auto wanted = query_.level.has_value() ?
		std::ranges::find(levelChoices, *query_.level, &cli::Choice<LogLevel>::value)->name :
		StringView {};

	auto lines = Vector<LogLine> {};
	auto level = StringView {};
	auto dropped = 0uLL;
	auto dropping = false;
	for (const auto part : std::views::split(StringView { *end }, '\n')) {
		auto text = StringView { part };
		if (text.ends_with('\r')) {
			text.remove_suffix(1uLL);
		}
		if (text.empty()) {
			continue;
		}

		/* a line without a header continues the message above it */
		constexpr auto header = StringView { "] [LogFile] [" };
		if (const auto at = text.find(header); text.starts_with('[') && at != StringView::npos) {
			const auto begin = at + header.size();
			level = text.substr(begin, text.find(']', begin) - begin);
			dropping = false;
		}

		/* before the filters, so `contains` cannot probe a secret */
		const auto search = foldedPath(text);
		dropping = dropping ||
			std::ranges::any_of(secrets, [&search](ref<const String> secret_) { return search.contains(secret_); });
		if (dropping) {
			++dropped;
			continue;
		}

		if ((wanted.empty() || level == wanted) && text.contains(query_.contains)) {
			lines.push_back({ level, text });
		}
	}

	out_.setColumns({ "level", "text" });
	const auto first = lines.size() > query_.limit ? lines.size() - query_.limit : 0uLL;
	for (auto i = first; i < lines.size(); ++i) {
		out_.addRow({ lines[i].level, lines[i].text });
	}

	out_.addRow({ "note", "lines older than the read window at the end of the file cannot be reached" });
	out_.addRow({ "note", "lines have a level and a text, but no source" });
	out_.addRow({ "note", "the newest lines can be missing, the log is written with a delay" });
	if (dropped > 0uLL) {
		const auto note = std::format("{} lines dropped because they hold a secret value", dropped);
		out_.addRow({ "note", note });
	}
	return cli::Outcome::eOk;
}

/**/

namespace {
	Optional<String> readEnd(ref<const std::filesystem::path> file_) {

		/* the stream opens for shared reading, the logger keeps writing */
		auto stream = std::ifstream { file_, std::ios::binary | std::ios::ate };
		if (not stream) {
			return {};
		}

		const auto position = std::streamoff { stream.tellg() };
		if (position < 0) {
			return {};
		}

		const auto size = static_cast<std::size_t>(position);
		const auto length = std::min(size, readWindow);
		stream.seekg(static_cast<std::streamoff>(size - length));

		auto end = String(length, '\0');
		if (not stream.read(end.data(), static_cast<std::streamsize>(length))) {
			return {};
		}

		if (size > length) {
			const auto newline = end.find('\n');
			end.erase(0uLL, newline == String::npos ? end.size() : newline + 1uLL);
		}

		/* a line still being written could hold half a secret, which would not match */
		const auto newline = end.rfind('\n');
		end.resize(newline == String::npos ? 0uLL : newline + 1uLL);
		return end;
	}

	Result<cli::Outcome, diag::Diagnostic> runLog(ref<const LogArgs> args_, ref<CommandOutput> out_) {

		/* without the configuration the secrets are unknown, so no line may leave */
		const auto engine = Engine::getEngine();
		if (engine == nullptr) {
			return diag::Diagnostic::error(codes::agt("not-run"), "the editor has no configuration to read");
		}

		const auto file = Logger::getFile();
		if (file.empty()) {
			return diag::Diagnostic::error(codes::agt("not-run"), "the editor writes no log file");
		}

		const auto contains = args_.contains.has_value() ? toByteString(*args_.contains) : String {};
		return writeLog(
			out_,
			file,
			secretValues(settingsTable(), engine->getConfig()),
			{ .limit = args_.limit, .level = args_.level, .contains = contains }
		);
	}
}
