#include "pch.h"

/**/

import Editor.Agent;
import Editor.Agent.Commands;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	const auto sheetDirectory = std::filesystem::path { HG_AGENT_SHEET_DIR };
	const auto sheetPath = sheetDirectory / "commands.md";
	const auto skillPath = sheetDirectory / "skills" / "heliogrim-editor" / "SKILL.md";

	/* one page */
	constexpr auto maxSheetLines = 70;

	constexpr StringView writeVariable = "HELIOGRIM_AGENT_SHEET_WRITE";
	constexpr StringView refreshHint =
		"is stale; run this test executable with HELIOGRIM_AGENT_SHEET_WRITE=1 and commit the files";

	/* one command that pages without a cursor, one that does not page */
	struct ListArgs {
		u32 limit = 5u;
	};

	struct ShowArgs {
		u32 depth = 1u;
	};

	constexpr auto listCommand = hg::engine::cli::command<ListArgs>(
		"list",
		"Lists.",
		hg::engine::cli::option<&ListArgs::limit>("limit", "Rows.", hg::engine::cli::range(1, 9))
	);

	constexpr auto showCommand = hg::engine::cli::command<ShowArgs>(
		"show",
		"Shows.",
		hg::engine::cli::option<&ShowArgs::depth>("depth", "Steps.")
	);

	template <typename Args_>
	[[nodiscard]] Result<hg::engine::cli::Outcome, hg::engine::diag::Diagnostic> runNothing(
		ref<const Args_>,
		ref<CommandOutput>
	);

	[[nodiscard]] CommandRegistry makeRegistry();

	[[nodiscard]] bool writeRequested();

	void writeFile(ref<const std::filesystem::path> path_, const StringView text_);

	/** The file with `\n` line ends, empty if it cannot be read. */
	[[nodiscard]] String readFile(ref<const std::filesystem::path> path_);
}

namespace hg::test {
	TEST(AgentCommandSheet, CommittedFilesMatchTheRegistry) {

		const auto registry = makeRegistry();
		const auto sheet = renderCommandSheet(registry);
		const auto skill = renderAgentSkill(registry);

		/* read before a refresh writes, so a stale file fails the run that refreshes it */
		const auto committedSheet = readFile(sheetPath);
		const auto committedSkill = readFile(skillPath);
		if (writeRequested()) {
			writeFile(sheetPath, sheet);
			writeFile(skillPath, skill);
		}

		EXPECT_EQ(committedSheet, sheet) << "commands.md " << refreshHint;
		EXPECT_EQ(committedSkill, skill) << "SKILL.md " << refreshHint;
	}

	TEST(AgentCommandSheet, ListsEveryCommandWithoutPathsOrCarriageReturns) {

		const auto registry = makeRegistry();

		const auto sheet = renderCommandSheet(registry);

		for (const auto& entry : registry.entries()) {
			EXPECT_NE(sheet.find(std::format("\n**{}**: ", entry.name)), String::npos) << entry.name;
		}
		EXPECT_FALSE(std::regex_search(sheet, std::regex { R"(\b[A-Za-z]:[/\\])" })) << sheet;
		EXPECT_EQ(sheet.find('\r'), String::npos);
		EXPECT_LE(std::ranges::count(sheet, '\n'), maxSheetLines);
	}

	TEST(AgentCommandSheet, EveryLimitOptionOfTheRegistryHasTheSameRangeAndDefault) {

		const auto registry = makeRegistry();

		auto texts = Vector<String> {};
		for (const auto& entry : registry.entries()) {
			for (const auto& parameter : entry.parameters) {
				if (parameter.label == "--limit <number>") {
					ASSERT_NE(parameter.text.find("Range:"), String::npos) << entry.name;
					texts.emplace_back(parameter.text.substr(parameter.text.find("Range:")));
				}
			}
		}

		ASSERT_FALSE(texts.empty());
		for (const auto& text : texts) {
			EXPECT_EQ(text, texts.front());
		}
	}

	TEST(AgentCommandSheet, DerivesTheSharedRulesFromTheEntries) {

		auto registry = CommandRegistry { [](ref<const std::function<void()>>) {} };
		registry.add<listCommand, runNothing<ListArgs>>(PermissionLevel::eRead);
		registry.add<showCommand, runNothing<ShowArgs>>(PermissionLevel::eRead);

		const auto sheet = renderCommandSheet(registry);

		EXPECT_NE(sheet.find("`list`\n"), String::npos) << sheet;
		EXPECT_NE(sheet.find("`show [--depth <number>]`\n- `--depth <number>`: Steps. Default: 1.\n"), String::npos) << sheet;
		EXPECT_EQ(
			sheet.substr(sheet.find("## Shared rules")),
			"## Shared rules\n"
			"\n"
			"- `--limit <number>` is taken by list. Range: 1 to 9. Default: 5.\n"
			"- Ids are guids as printed by `find`.\n"
		);
	}
}

/**/

namespace {
	template <typename Args_>
	Result<hg::engine::cli::Outcome, hg::engine::diag::Diagnostic> runNothing(ref<const Args_>, ref<CommandOutput>) {
		return hg::engine::cli::Outcome::eOk;
	}

	CommandRegistry makeRegistry() {
		auto registry = CommandRegistry { [](ref<const std::function<void()>>) {} };
		registerCommands(registry);
		return registry;
	}

	bool writeRequested() {
		const auto* const value = std::getenv(writeVariable.data());
		return value != nullptr && StringView { value } == "1";
	}

	void writeFile(ref<const std::filesystem::path> path_, const StringView text_) {
		std::filesystem::create_directories(path_.parent_path());
		auto file = std::ofstream { path_, std::ios::binary };
		file << text_;
		file.close();
		EXPECT_TRUE(file.good()) << "cannot write " << path_;
	}

	String readFile(ref<const std::filesystem::path> path_) {
		auto file = std::ifstream { path_, std::ios::binary };
		auto text = String { std::istreambuf_iterator<char> { file }, std::istreambuf_iterator<char> {} };
		std::erase(text, '\r');
		return text;
	}
}
