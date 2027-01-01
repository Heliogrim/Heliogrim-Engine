#include "pch.h"

/**/

#include <Engine.Scheduler.Test/TestSchedulerEngine.hpp>

import Editor.Agent;
import Editor.Agent.Commands;
import Engine.Common;
import Engine.Core;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	[[nodiscard]] RunResult run(const std::span<const StringView> tokens_);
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
}

/**/

namespace {
	RunResult run(const std::span<const StringView> tokens_) {
		auto registry = CommandRegistry {
			[](ref<const std::function<void()>> closure_) { closure_(); },
			"C:/project"
		};
		registerCommands(registry);
		return registry.run(PermissionLevel::eRead, tokens_, "tester");
	}
}
