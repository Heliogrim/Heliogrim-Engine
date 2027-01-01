#include "pch.h"

/**/

#include <stdlib.h>
#include <Editor.Agent.Test/PingFixture.hpp>

/**/

import Editor.Agent;
import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

#if defined(_WIN32)

namespace {
	struct ClientRun {
		int exit = 0;
		String out;
		String err;
	};

	[[nodiscard]] String slurp(ref<const std::filesystem::path> file_);
}

namespace hg::test {
	/* a project folder, a profile of its own and the real client */
	class Client :
		public ::testing::Test {
	protected:
		std::filesystem::path base;
		std::filesystem::path project;
		std::filesystem::path previous;
		String profile;

		void SetUp() override {
			const auto* const info = ::testing::UnitTest::GetInstance()->current_test_info();
			base = std::filesystem::path { HG_AGENT_WORK } / info->name();
			project = base / "project";
			std::filesystem::remove_all(base);
			std::filesystem::create_directories(project / "sub" / "folder");
			std::filesystem::create_directories(base / "elsewhere");

			char* value = nullptr;
			size_t size = 0;
			_dupenv_s(&value, &size, "LOCALAPPDATA");
			profile = value == nullptr ? "" : value;
			free(value);
			_putenv_s("LOCALAPPDATA", (base / "profile").string().c_str());

			previous = std::filesystem::current_path();
			std::filesystem::current_path(project);
			PingFixture::calls = 0;
		}

		void TearDown() override {
			std::filesystem::current_path(previous);
			_putenv_s("LOCALAPPDATA", profile.c_str());
		}

		[[nodiscard]] ClientRun client(ref<const String> arguments_) const {
			const auto out = base / "out.txt";
			const auto err = base / "err.txt";
			const auto command = std::format(
				R"(""{}" {} >"{}" 2>"{}"")",
				HG_AGENT_TOOL,
				arguments_,
				out.string(),
				err.string()
			);
			const auto exit = std::system(command.c_str());
			return ClientRun { exit, slurp(out), slurp(err) };
		}
	};

	TEST_F(Client, RunsACommandAfterConnect) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());

		const auto connected = client("connect --name \"Test Client\"");
		ASSERT_EQ(connected.exit, 0) << connected.err;

		const auto result = client("ping");
		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_EQ(result.out, "id\npong\n");
		EXPECT_EQ(result.err, "");
		EXPECT_EQ(PingFixture::calls, 1);
	}

	TEST_F(Client, FindsTheEditorFromASubFolder) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		std::filesystem::current_path(project / "sub" / "folder");

		ASSERT_EQ(client("connect").exit, 0);
		EXPECT_EQ(client("ping").out, "id\npong\n");
	}

	TEST_F(Client, NeedsASession) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());

		const auto result = client("ping");
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("nothing was sent: session unknown, run connect"), String::npos) << result.err;
		EXPECT_EQ(PingFixture::calls, 0);
	}

	TEST_F(Client, IsRefusedWithAWrongToken) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		ASSERT_EQ(client("connect").exit, 0);

		for (const auto& entry : std::filesystem::directory_iterator { base / "profile" / "Heliogrim" / "Agent" }) {
			std::ofstream { entry.path(), std::ios::trunc } << String(64, '0');
		}

		const auto result = client("ping");
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("refused: session unknown, run connect"), String::npos) << result.err;
		EXPECT_EQ(PingFixture::calls, 0);
	}

	TEST_F(Client, ReportsARefusedApproval) {

		auto endpoint = PipeEndpoint {
			project,
			PingFixture::makeRegistry(),
			[](String, std::function<void(bool)> done_) { done_(false); },
			PingFixture::runAtOnce
		};
		ASSERT_TRUE(endpoint.start().has_value());

		const auto result = client("connect");
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("refused: the connect request was refused"), String::npos) << result.err;
	}

	TEST_F(Client, IsRefusedWhenNobodyAnswers) {

		auto endpoint = PipeEndpoint {
			project,
			PingFixture::makeRegistry(),
			[](String, std::function<void(bool)>) {},
			PingFixture::runAtOnce,
			std::chrono::milliseconds { 100 }
		};
		ASSERT_TRUE(endpoint.start().has_value());

		const auto result = client("connect");
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("refused: the connect request was refused"), String::npos) << result.err;
	}

	TEST_F(Client, SendsNothingOutsideAProject) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		std::filesystem::current_path(base / "elsewhere");

		const auto result = client("ping");
		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(
			result.err.find("nothing was sent: no editor is running for this folder or one of its parents"),
			String::npos
		) << result.err;
		EXPECT_EQ(PingFixture::calls, 0);
	}

	TEST_F(Client, AnswersTheBuiltInHelp) {

		auto endpoint = PipeEndpoint { project, PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		ASSERT_EQ(client("connect").exit, 0);

		const auto result = client("--help");

		EXPECT_EQ(result.exit, 0) << result.err;
		EXPECT_NE(result.out.find("usage: Heliogrim-Tool.Agent <command>"), String::npos) << result.out;
		EXPECT_NE(result.out.find("ping"), String::npos) << result.out;
	}

	TEST_F(Client, ReportsAnUnknownOutcomeWhenTheEditorLeaves) {

		auto held = std::function<void()> {};
		auto arrived = std::binary_semaphore { 0 };
		auto endpoint = make_uptr<PipeEndpoint>(
			project,
			PingFixture::makeRegistry(),
			PingFixture::allow,
			[&](std::function<void()> work_) {
				held = std::move(work_);
				arrived.release();
			}
		);
		ASSERT_TRUE(endpoint->start().has_value());
		ASSERT_EQ(client("connect").exit, 0);

		auto running = std::async(std::launch::async, [this] { return client("ping"); });
		arrived.acquire();
		endpoint.reset();
		const auto result = running.get();

		EXPECT_EQ(result.exit, 1);
		EXPECT_NE(result.err.find("no reply from the editor, the outcome is unknown"), String::npos) << result.err;
		EXPECT_EQ(PingFixture::calls, 0);
	}
}

/**/

namespace {
	String slurp(ref<const std::filesystem::path> file_) {
		auto stream = std::ifstream { file_, std::ios::binary };
		return String { std::istreambuf_iterator<char> { stream }, std::istreambuf_iterator<char> {} };
	}
}

#endif
