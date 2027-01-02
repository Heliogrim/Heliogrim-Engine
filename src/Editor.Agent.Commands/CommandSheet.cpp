#include "CommandSheet.hpp"

import Editor.Agent;
import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	constexpr StringView sheetHead =
		"# Heliogrim editor commands\n"
		"\n"
		"Call `Heliogrim-Tool.Agent <command> [arguments]` from inside the project folder. The first call asks the "
		"author for approval in the editor and can wait up to 120 s. Exit codes: 0 ok, 1 failed, 2 usage.\n";

	/* described once under the shared rules instead of per command */
	constexpr StringView sharedOptions[] { "--limit <number>", "--after <text>", "--format <text|json>" };

	void appendCommand(ref<String> sheet_, ref<const CommandEntry> entry_);

	/* who takes `label_`, and its text; nothing if no command does */
	void appendSharedRule(ref<String> sheet_, const std::span<const CommandEntry> entries_, const StringView label_);

	constexpr StringView skillHead =
		"---\n"
		"name: heliogrim-editor\n"
		"description: Use for questions about the open Heliogrim project (scene, actors, assets, references, "
		"problems, settings, log). Asks the running editor instead of reading project files.\n"
		"---\n"
		"\n"
		"# Reading the open Heliogrim project\n"
		"\n"
		"- Use the commands below instead of reading or editing project files.\n"
		"- Start with `status`.\n"
		"- Find ids with `find` or `tree`, then `describe`.\n"
		"- The interface is read-only.\n"
		"- Secret values print as `<secret>`. Do not search for them elsewhere.\n"
		"\n";
}

String hg::editor::agent::renderCommandSheet(ref<const CommandRegistry> registry_) {

	const auto entries = registry_.entries();
	auto sorted = Vector<CommandEntry> { entries.begin(), entries.end() };
	std::ranges::sort(sorted, {}, &CommandEntry::name);

	auto sheet = String { sheetHead };
	for (const auto& entry : sorted) {
		appendCommand(sheet, entry);
	}

	sheet += "\n## Shared rules\n\n";
	for (const auto option : sharedOptions) {
		appendSharedRule(sheet, sorted, option);
	}
	sheet += "- Ids are guids as printed by `find`.\n";
	return sheet;
}

String hg::editor::agent::renderAgentSkill(ref<const CommandRegistry> registry_) {
	auto skill = String { skillHead };
	skill += renderCommandSheet(registry_);
	return skill;
}

/**/

namespace {
	void appendCommand(ref<String> sheet_, ref<const CommandEntry> entry_) {

		auto call = String { entry_.name };
		auto rows = String {};
		for (const auto& parameter : entry_.parameters) {
			if (std::ranges::contains(sharedOptions, StringView { parameter.label })) {
				continue;
			}

			std::format_to(std::back_inserter(call), " {}", parameter.usage);
			std::format_to(std::back_inserter(rows), "- `{}`: {}\n", parameter.label, parameter.text);
		}
		std::format_to(std::back_inserter(sheet_), "\n**{}**: {}\n`{}`\n{}", entry_.name, entry_.help, call, rows);
	}

	void appendSharedRule(ref<String> sheet_, const std::span<const CommandEntry> entries_, const StringView label_) {

		struct Taker {
			StringView command;
			StringView text;
		};

		auto takers = Vector<Taker> {};
		auto names = String {};
		for (const auto& entry : entries_) {
			for (const auto& parameter : entry.parameters) {
				if (parameter.label != label_) {
					continue;
				}

				/* a ranged option is summed up by its range and default */
				const auto text = StringView { parameter.text };
				const auto range = text.find("Range:");
				takers.emplace_back(entry.name, range == StringView::npos ? text : text.substr(range));
				std::format_to(std::back_inserter(names), "{}{}", names.empty() ? "" : ", ", entry.name);
			}
		}
		if (takers.empty()) {
			return;
		}

		std::format_to(std::back_inserter(sheet_), "- `{}` is taken by {}.", label_, names);
		const auto common = takers.front().text;
		if (std::ranges::all_of(takers, [common](ref<const Taker> taker_) { return taker_.text == common; })) {
			std::format_to(std::back_inserter(sheet_), " {}\n", common);
			return;
		}

		sheet_ += '\n';
		for (const auto& taker : takers) {
			std::format_to(std::back_inserter(sheet_), "  - {}: {}\n", taker.command, taker.text);
		}
	}
}
