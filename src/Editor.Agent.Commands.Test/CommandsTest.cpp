#include "pch.h"

/**/

#include <Engine.Scheduler.Test/TestSchedulerEngine.hpp>

import Editor.Agent;
import Editor.Agent.Commands;
import Editor.Agent.Protocol;
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] RunResult run(const std::span<const StringView> tokens_);

	[[nodiscard]] ObjectDiagnostic diagnosticOf(String id_, String message_);

	/* The file is next to the test binary, inside the build tree. */
	[[nodiscard]] std::filesystem::path writeTestLog(const StringView name_, const StringView content_);

	[[nodiscard]] String logLine(const StringView level_, const StringView text_);
}

namespace hg::test {
	TEST(AgentCommands, StatusNamesTheProjectAndTheClient) {

		const StringView tokens[] { "status" };
		const auto result = run(tokens);

		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_NE(result.out.find("project root\tC:/project\n"), String::npos) << result.out;
		EXPECT_NE(result.out.find("client\ttester\n"), String::npos) << result.out;
		EXPECT_NE(result.out.find("protocol version\t1\n"), String::npos) << result.out;
	}

	TEST(AgentCommands, HelpListsAndDescribes) {

		const StringView list[] { "help" };
		const auto all = run(list);

		EXPECT_EQ(all.exit, 0) << all.err;
		EXPECT_NE(all.out.find("status\t"), String::npos) << all.out;
		EXPECT_NE(all.out.find("help\t"), String::npos) << all.out;

		const StringView one[] { "help", "status" };
		const auto described = run(one);

		EXPECT_EQ(described.exit, 0) << described.err;
		EXPECT_NE(described.out.find("usage: Heliogrim-Tool.Agent status"), String::npos) << described.out;
	}

	TEST(AgentCommands, HelpDoesNotNeedTheSafePoint) {

		auto registry = CommandRegistry { [](ref<const std::function<void()>>) {}, "C:/project" };
		registerCommands(registry);
		const StringView tokens[] { "help" };

		const auto result = registry.run(PermissionLevel::eRead, tokens, "tester");

		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_NE(result.out.find("status\t"), String::npos) << result.out;
	}

	TEST(AgentModule, StopsAfterAStartWithoutAProject) {

		auto engine = hg::test::TestSchedulerEngine {};
		auto agent = AgentModule { engine };

		agent.start();
		agent.stop();
	}

	TEST(AgentCommands, HelpOfAnUnknownNameIsBadUsage) {

		const StringView tokens[] { "help", "nothing" };
		const auto result = run(tokens);

		EXPECT_EQ(result.exit, 2);
		EXPECT_EQ(result.out, "");
		EXPECT_NE(result.err.find("no command of this name"), String::npos) << result.err;
	}

	TEST(AgentReadCommands, LimitOutsideTheRangeIsBadUsage) {

		const StringView low[] { "find", "--type", "Texture", "--limit", "0" };
		const StringView high[] { "tree", "--limit", "501" };

		const auto below = run(low);
		const auto above = run(high);

		EXPECT_EQ(below.exit, 2) << below.err;
		EXPECT_EQ(above.exit, 2) << above.err;
	}

	TEST(AgentReadCommands, FailWithoutAUiModel) {

		const StringView assetQuery[] { "find", "--type", "Texture" };
		const StringView actorQuery[] { "find", "--label", "a" };
		const StringView tree[] { "tree" };
		const StringView selection[] { "selection" };
		const StringView describe[] { "describe", "00000000-0000-0000-0000-000000000000" };

		for (const auto tokens : { std::span<const StringView> { assetQuery }, std::span<const StringView> { actorQuery },
			std::span<const StringView> { tree }, std::span<const StringView> { selection },
			std::span<const StringView> { describe } }) {

			const auto result = run(tokens);

			EXPECT_EQ(result.exit, 1) << result.err;
			EXPECT_FALSE(result.err.empty());
			EXPECT_EQ(result.out, "");
		}
	}

	TEST(AgentReadCommands, FindRefusesMixedOrMissingFilters) {

		const StringView none[] { "find" };
		const StringView mixed[] { "find", "--name", "a", "--label", "b" };

		const auto without = run(none);
		const auto both = run(mixed);

		EXPECT_EQ(without.exit, 1) << without.err;
		EXPECT_EQ(both.exit, 1) << both.err;
		EXPECT_NE(both.err.find("either asset filters"), String::npos) << both.err;
	}

	TEST(AgentPaging, PagesASortedListByCursor) {

		const String ids[] { "a", "b", "c", "d", "e" };

		const auto first = pageAfter(ids, "", 2u);
		const auto second = pageAfter(ids, "b", 2u);
		const auto last = pageAfter(ids, "d", 2u);
		const auto gone = pageAfter(ids, "bb", 2u);

		EXPECT_EQ(first.begin, 0uLL);
		EXPECT_EQ(first.end, 2uLL);
		EXPECT_TRUE(first.hasMore);
		EXPECT_EQ(second.begin, 2uLL);
		EXPECT_EQ(second.end, 4uLL);
		EXPECT_EQ(last.begin, 4uLL);
		EXPECT_EQ(last.end, 5uLL);
		EXPECT_FALSE(last.hasMore);
		EXPECT_EQ(gone.begin, 2uLL);
	}

	TEST(AgentTypeNames, NamesKnownTypesAndPrintsTheHashOfOthers) {

		const auto known = "Texture"_typeId;
		const auto unknown = "NoSuchType"_typeId;

		EXPECT_EQ(typeName(known), "Texture");
		EXPECT_EQ(typeName(unknown), std::format("{}", unknown.data));
	}

	TEST(AgentCommands, ReadCommandsRejectBadUsage) {

		const StringView noId[] { "refs-from" };
		const StringView low[] { "refs-to", "x", "--limit", "0" };
		const StringView high[] { "problems", "--limit", "501" };
		const StringView fixNoId[] { "fix-list" };

		const auto first = run(noId);
		const auto second = run(low);
		const auto third = run(high);
		const auto fourth = run(fixNoId);

		EXPECT_EQ(first.exit, 2) << first.err;
		EXPECT_EQ(second.exit, 2) << second.err;
		EXPECT_EQ(third.exit, 2) << third.err;
		EXPECT_EQ(fourth.exit, 2) << fourth.err;
	}

	TEST(AgentCommands, ReadCommandsFailWithoutAScene) {

		constexpr auto id = StringView { "00000000-0000-0000-0000-000000000001" };
		const StringView refsFrom[] { "refs-from", id };
		const StringView refsTo[] { "refs-to", id };
		const StringView validate[] { "validate" };
		const StringView problems[] { "problems" };
		const StringView fixList[] { "fix-list", id };

		for (const auto& tokens : {
			std::span<const StringView> { refsFrom },
			std::span<const StringView> { refsTo },
			std::span<const StringView> { validate },
			std::span<const StringView> { problems },
			std::span<const StringView> { fixList }
		}) {
			const auto result = run(tokens);

			EXPECT_EQ(result.exit, 1) << tokens.front() << result.err;
			EXPECT_NE(result.err, "") << tokens.front();
			EXPECT_EQ(result.out, "") << tokens.front();
		}
	}

	TEST(AgentDiagnostics, ProblemsAreSortedByIdAndPaged) {

		auto entries = Vector<ObjectDiagnostic> {};
		entries.push_back(diagnosticOf("b", "third"));
		entries.push_back(diagnosticOf("a", "second"));
		entries.push_back(diagnosticOf("a", "first"));
		auto first = CommandOutput {};
		auto second = CommandOutput {};

		writeProblems(first, entries, "", 1u);
		writeProblems(second, entries, "a#000000", 1u);

		EXPECT_NE(first.toText().find("first"), String::npos) << first.toText();
		EXPECT_EQ(first.toText().find("second"), String::npos) << first.toText();
		EXPECT_NE(second.toText().find("second"), String::npos) << second.toText();
		EXPECT_EQ(second.toText().find("third"), String::npos) << second.toText();
	}

	TEST(AgentDiagnostics, TheActorIdOfANoteEndsWithTheGuidText) {

		for (const auto id : { StringView { "1-2-3-4" }, StringView { "1234-567-890-12345" } }) {
			const auto note = std::format("level x / actor {}: broken", id);

			EXPECT_EQ(actorIdOfNote(note).value_or(""), id) << note;
		}
		EXPECT_FALSE(actorIdOfNote("level x: broken").has_value());
		EXPECT_FALSE(actorIdOfNote("level x / actor nothing").has_value());
	}

	TEST(AgentDiagnostics, FixesAreListedWithoutTheirValues) {

		auto fix = diag::Fix {};
		fix.title = "rename the field";
		fix.recordEdits.push_back({ {}, "private value" });
		auto entries = Vector<ObjectDiagnostic> {};
		entries.push_back({
			"a",
			diag::Diagnostic::error(codes::agt("not-run"), "broken").fix(std::move(fix))
		});
		auto out = CommandOutput {};

		writeFixes(out, entries, "", 50u);

		const auto text = out.toText();
		EXPECT_NE(text.find("rename the field"), String::npos) << text;
		EXPECT_NE(text.find("1 record edits"), String::npos) << text;
		EXPECT_EQ(text.find("private value"), String::npos) << text;
	}

	TEST(AgentSettings, SecretValueIsNeverPrinted) {

		auto config = Config {};
		const auto& provider = config.registerProvider(make_uptr<cfg::SystemProvider>());
		ASSERT_TRUE(config.init(StringView { "test.token" }, String { "s3cr3t-value" }, query_provider_id(provider)).has_value());
		ASSERT_TRUE(config.init(StringView { "test.open" }, u32 { 7u }, query_provider_id(provider)).has_value());
		const Setting table[] {
			{ "test.token", "text", StringView { "test.token" }, true, "a token" },
			{ "test.open", "u32", StringView { "test.open" }, false, "an open value" }
		};
		auto out = CommandOutput {};

		writeSettings(out, table, config, "", "", 50u);

		const auto text = out.toText();
		EXPECT_NE(text.find("test.token\ttext\t<secret>"), String::npos) << text;
		EXPECT_NE(text.find("test.open\tu32\t7\tan open value"), String::npos) << text;
		EXPECT_EQ(text.find("s3cr3t-value"), String::npos) << text;
	}

	TEST(AgentSettings, AValueHoldingASecretIsHidden) {

		auto config = Config {};
		const auto& provider = config.registerProvider(make_uptr<cfg::SystemProvider>());
		const auto source = query_provider_id(provider);
		ASSERT_TRUE(config.init(StringView { "test.secret" }, String { "C:/Users/somebody/.cache/" }, source).has_value());
		ASSERT_TRUE(config.init(StringView { "test.copy" }, String { "c:\\users\\\\Somebody\\.cache" }, source).has_value());
		const Setting table[] {
			{ "test.secret", "path", StringView { "test.secret" }, true, "secret path" },
			{ "test.copy", "path", StringView { "test.copy" }, false, "same path" }
		};
		auto out = CommandOutput {};
		auto filtered = CommandOutput {};

		writeSettings(out, table, config, "", "", 50u);
		writeSettings(filtered, table, config, "COPY", "", 50u);

		const auto text = out.toText();
		EXPECT_NE(text.find("test.copy\tpath\t<secret>"), String::npos) << text;
		EXPECT_EQ(text.find("omebody"), String::npos) << text;
		const auto filteredText = filtered.toText();
		EXPECT_NE(filteredText.find("test.copy"), String::npos) << filteredText;
		EXPECT_EQ(filteredText.find("test.secret"), String::npos) << filteredText;
	}

	TEST(AgentSettings, LimitOutsideTheRangeIsBadUsage) {

		const StringView low[] { "settings-list", "--limit", "0" };
		const StringView high[] { "settings-list", "--limit", "501" };

		const auto none = run(low);
		const auto many = run(high);

		EXPECT_EQ(none.exit, 2) << none.err;
		EXPECT_EQ(many.exit, 2) << many.err;
	}

	TEST(AgentLog, ShowsTheLastLinesAndFilters) {

		const auto file = writeTestLog(
			"agent-log-filter.log",
			logLine("info", "alpha") + logLine("error", "beta") + logLine("info", "gamma") + "partial"
		);
		auto last = CommandOutput {};
		auto errors = CommandOutput {};
		auto matching = CommandOutput {};

		const auto read = writeLog(last, file, {}, { .limit = 2u });
		ASSERT_TRUE(read.has_value());
		ASSERT_TRUE(writeLog(errors, file, {}, { .level = LogLevel::eError }).has_value());
		ASSERT_TRUE(writeLog(matching, file, {}, { .contains = "gam" }).has_value());

		const auto lastText = last.toText();
		EXPECT_EQ(lastText.find("alpha"), String::npos) << lastText;
		EXPECT_NE(lastText.find("beta"), String::npos) << lastText;
		EXPECT_NE(lastText.find("gamma"), String::npos) << lastText;
		EXPECT_EQ(lastText.find("partial"), String::npos) << lastText;
		const auto errorText = errors.toText();
		EXPECT_NE(errorText.find("beta"), String::npos) << errorText;
		EXPECT_EQ(errorText.find("gamma"), String::npos) << errorText;
		const auto matchingText = matching.toText();
		EXPECT_NE(matchingText.find("gamma"), String::npos) << matchingText;
		EXPECT_EQ(matchingText.find("beta"), String::npos) << matchingText;
	}

	TEST(AgentLog, ReadsOnlyTheEndOfALargeFile) {

		const auto file = writeTestLog(
			"agent-log-large.log",
			"head-marker " + String(300uLL * 1024uLL, 'x') + "\n" + logLine("info", "tail-marker")
		);
		auto out = CommandOutput {};

		ASSERT_TRUE(writeLog(out, file, {}, {}).has_value());

		const auto text = out.toText();
		EXPECT_NE(text.find("tail-marker"), String::npos);
		EXPECT_EQ(text.find("head-marker"), String::npos);
		EXPECT_EQ(text.find("xxxx"), String::npos);
	}

	TEST(AgentLog, DropsAndCountsLinesWithASecret) {

		const auto file = writeTestLog(
			"agent-log-secret.log",
			logLine("info", "cache at c:\\Users\\Somebody\\.cache\\x") + logLine("info", "harmless")
		);
		const String secrets[] { "C:/Users/somebody/.cache" };
		auto out = CommandOutput {};

		ASSERT_TRUE(writeLog(out, file, secrets, {}).has_value());

		const auto text = out.toText();
		EXPECT_EQ(text.find("Somebody"), String::npos) << text;
		EXPECT_NE(text.find("harmless"), String::npos) << text;
		EXPECT_NE(text.find("1 lines dropped"), String::npos) << text;
	}

	TEST(AgentLog, MissingFileIsADiagnostic) {

		auto out = CommandOutput {};

		const auto result = writeLog(out, "agent-log-missing.log", {}, {});

		EXPECT_FALSE(result.has_value());
	}

	TEST(AgentLog, LimitOutsideTheRangeIsBadUsage) {

		const StringView low[] { "log", "--limit", "0" };
		const StringView high[] { "log", "--limit", "501" };

		const auto none = run(low);
		const auto many = run(high);

		EXPECT_EQ(none.exit, 2) << none.err;
		EXPECT_EQ(many.exit, 2) << many.err;
	}
}

/**/

namespace {
	std::filesystem::path writeTestLog(const StringView name_, const StringView content_) {
		auto path = std::filesystem::path { testing::internal::GetArgvs().front() }.parent_path() / name_;
		auto stream = std::ofstream { path, std::ios::binary | std::ios::trunc };
		stream << content_;
		return path;
	}

	String logLine(const StringView level_, const StringView text_) {
		return std::format("[2027-01-02 10:00:00.000] [LogFile] [{}] {}\r\n", level_, text_);
	}

	ObjectDiagnostic diagnosticOf(String id_, String message_) {
		return {
			std::move(id_),
			diag::Diagnostic::error(codes::agt("not-run"), std::move(message_))
		};
	}

	RunResult run(const std::span<const StringView> tokens_) {
		auto registry = CommandRegistry {
			[](ref<const std::function<void()>> closure_) { closure_(); },
			"C:/project"
		};
		registerCommands(registry);
		return registry.run(PermissionLevel::eRead, tokens_, "tester");
	}
}
