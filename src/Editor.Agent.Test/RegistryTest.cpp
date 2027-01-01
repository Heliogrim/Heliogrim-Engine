#include "pch.h"

/**/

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
	struct ListArgs {
		u32 limit = 2;
		cli::Format format = cli::Format::eText;
		bool fail = false;
	};

	constexpr auto listCommand = cli::command<ListArgs>(
		"list",
		"Lists things.",
		cli::option<&ListArgs::limit>("limit", "Rows per page.", cli::range(1, 500)),
		cli::option<&ListArgs::format>("format", "Output format.", cli::formats),
		cli::option<&ListArgs::fail>("fail", "Fails.")
	);

	int calls = 0;

	Result<cli::Outcome, diag::Diagnostic> runList(ref<const ListArgs> args_, ref<CommandOutput> out_);

	[[nodiscard]] CommandRegistry makeRegistry(ref<int> safePoints_);
}

namespace hg::test {
	TEST(CommandRegistry, RendersAPageAsText) {

		auto safePoints = 0;
		const auto registry = makeRegistry(safePoints);
		const StringView tokens[] { "list" };
		const auto result = registry.run(PermissionLevel::eRead, tokens);

		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_EQ(result.out, "id\tname\n1\tfirst\n2\tsec\"ond\nnext: 2\n");
		EXPECT_EQ(result.err, "");
		EXPECT_EQ(safePoints, 1);
	}

	TEST(CommandRegistry, RendersAPageAsJson) {

		auto safePoints = 0;
		const auto registry = makeRegistry(safePoints);
		const StringView tokens[] { "list", "--format", "json" };
		const auto result = registry.run(PermissionLevel::eRead, tokens);

		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_EQ(
			result.out,
			"{\"rows\":[{\"id\":\"1\",\"name\":\"first\"},{\"id\":\"2\",\"name\":\"sec\\\"ond\"}],\"next\":\"2\"}\n"
		);
	}

	TEST(CommandRegistry, RefusesWithoutCallingTheHandler) {

		auto safePoints = 0;
		const auto registry = makeRegistry(safePoints);
		calls = 0;

		const std::pair<Vector<StringView>, int> cases[] {
			{ { "nothing" }, 2 },
			{ { "list", "--limit", "0" }, 2 },
			{ { "list", "--unknown" }, 2 }
		};
		for (const auto& [tokens, exit] : cases) {
			const auto result = registry.run(PermissionLevel::eRead, tokens);
			EXPECT_EQ(result.exit, exit) << result.err;
			EXPECT_NE(result.err, "");
			EXPECT_EQ(result.out, "");
		}
		EXPECT_EQ(calls, 0);
		EXPECT_EQ(safePoints, 0);
	}

	TEST(CommandRegistry, RefusesACommandAboveTheGrantedLevel) {

		auto safePoints = 0;
		auto registry = CommandRegistry { [&](ref<const std::function<void()>> closure_) { closure_(); } };
		registry.add<listCommand, runList>(PermissionLevel::ePropose);
		calls = 0;

		const StringView tokens[] { "list" };
		const auto result = registry.run(PermissionLevel::eRead, tokens);
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("needs a higher permission level"), String::npos) << result.err;
		EXPECT_EQ(calls, 0);

		EXPECT_EQ(registry.run(PermissionLevel::ePropose, tokens).exit, 0);
		EXPECT_EQ(calls, 1);
	}

	TEST(CommandRegistry, ReportsASafePointThatDropsTheCall) {

		auto registry = CommandRegistry { [](ref<const std::function<void()>>) {} };
		registry.add<listCommand, runList>(PermissionLevel::eRead);
		calls = 0;
		const StringView tokens[] { "list" };

		const auto result = registry.run(PermissionLevel::eRead, tokens);

		EXPECT_EQ(result.exit, 1);
		const auto expected = diag::render(
			diag::Diagnostic::error(codes::agt("not-run"), "the editor did not reach a safe point")
		);
		EXPECT_NE(result.err.find(expected), String::npos) << result.err;
		EXPECT_EQ(calls, 0);
	}

	TEST(CommandRegistry, ReportsAHandlerFailure) {

		auto safePoints = 0;
		const auto registry = makeRegistry(safePoints);
		const StringView tokens[] { "list", "--fail" };
		const auto result = registry.run(PermissionLevel::eRead, tokens);

		EXPECT_EQ(result.exit, 1);
		EXPECT_EQ(result.out, "");
		EXPECT_NE(result.err.find("the handler failed"), String::npos) << result.err;
	}

	TEST(CommandRegistry, PrintsHelp) {

		auto safePoints = 0;
		const auto registry = makeRegistry(safePoints);

		const auto all = registry.run(PermissionLevel::eRead, {});
		EXPECT_EQ(all.exit, 0);
		EXPECT_EQ(
			all.out,
			"usage: Heliogrim-Tool.Agent <command> [<args>]\n"
			"\n"
			"  connect     Asks the user to let this client read the project.\n  list        Lists things.\n"
			"  -h, --help  Show this help.\n"
			"\n"
			"heliogrim-editor-agent-interface:editor-only\n"
		);

		const StringView tokens[] { "list", "--help" };
		const auto one = registry.run(PermissionLevel::eRead, tokens);
		EXPECT_EQ(one.exit, 0);
		EXPECT_EQ(
			one.out,
			"usage: Heliogrim-Tool.Agent list [--limit <number>] [--format <text|json>] [--fail]\n"
			"\n"
			"Lists things.\n"
			"\n"
			"  --limit <number>      Rows per page. Range: 1 to 500. Default: 2.\n"
			"  --format <text|json>  Output format. Default: text.\n"
			"  --fail                Fails.\n"
			"  -h, --help            Show this help.\n"
		);
		EXPECT_EQ(safePoints, 0);
	}

	TEST(CleanText, RemovesHiddenCharactersAndCuts) {

		const auto dirty = StringView {
			"a\x1B" "b\0c\xE2\x80\x8B" "d\xE2\x80\xAE" "e\xE2\x81\xA6\xEF\xBB\xBF\t\nf \xC3\xA4", 25
		};
		EXPECT_EQ(cleanText(dirty), "abcdef \xC3\xA4");
		EXPECT_EQ(cleanText("abcdef", 4), "abcd[cut]");
		EXPECT_EQ(cleanText("abc\xC3\xA4", 4), "abc[cut]");
		EXPECT_EQ(cleanText("abcd", 4), "abcd");
	}
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runList(ref<const ListArgs> args_, ref<CommandOutput> out_) {
		++calls;
		if (args_.fail) {
			return diag::Diagnostic::error(hg::editor::agent::codes::agt("not-run"), "the handler failed");
		}

		out_.setColumns({ "id", "name" });
		out_.addRow({ "1", "first" });
		out_.addRow({ "2", "sec\"\tond" });
		out_.setNext("2");
		return cli::Outcome::eOk;
	}

	CommandRegistry makeRegistry(ref<int> safePoints_) {
		auto registry = CommandRegistry {
			[&safePoints_](ref<const std::function<void()>> closure_) {
				++safePoints_;
				closure_();
			}
		};
		registry.add<listCommand, runList>(PermissionLevel::eRead);
		return registry;
	}
}
