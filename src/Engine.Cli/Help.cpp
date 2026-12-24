module;

#include <algorithm>
#include <format>
#include <iterator>
#include <span>

module Engine.Cli;

import Engine.Common;

using namespace hg::engine::cli;
using namespace hg;

namespace {
	constexpr auto helpLabel = StringView { "-h, --help" };

	void appendRow(ref<String> out_, const StringView label_, const size_t width_, const StringView text_);
}

String hg::engine::cli::renderHelp(
	const StringView program_,
	const StringView command_,
	const StringView help_,
	const std::span<const HelpEntry> entries_
) {
	auto result = std::format("usage: {}", program_);
	if (not command_.empty()) {
		std::format_to(std::back_inserter(result), " {}", command_);
	}

	auto width = helpLabel.size();
	for (const auto& entry : entries_) {
		std::format_to(std::back_inserter(result), " {}", entry.usage);
		width = std::max(width, entry.label.size());
	}
	std::format_to(std::back_inserter(result), "\n\n{}\n\n", help_);

	for (const auto& entry : entries_) {
		appendRow(result, entry.label, width, entry.text);
	}
	appendRow(result, helpLabel, width, "Show this help.");
	return result;
}

String hg::engine::cli::helpText(const StringView program_, const std::span<const CommandInfo> commands_) {
	auto width = helpLabel.size();
	for (const auto& command : commands_) {
		width = std::max(width, command.name.size());
	}

	auto result = std::format("usage: {} <command> [<args>]\n\n", program_);
	for (const auto& command : commands_) {
		appendRow(result, command.name, width, command.help);
	}
	appendRow(result, helpLabel, width, "Show this help.");
	return result;
}

/**/

namespace {
	void appendRow(ref<String> out_, const StringView label_, const size_t width_, const StringView text_) {
		std::format_to(std::back_inserter(out_), "  {:<{}}  {}\n", label_, width_, text_);
	}
}
