#include "pch.h"

/**/

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <Editor.Agent.Test/PingFixture.hpp>

/**/

import Editor.Agent;
import Editor.Agent.Protocol;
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
	struct FloodArgs {};

	constexpr auto floodCommand = cli::command<FloodArgs>("flood", "Answers too much.");

	Result<cli::Outcome, diag::Diagnostic> runFlood(ref<const FloodArgs>, ref<CommandOutput> out_);

	[[nodiscard]] std::filesystem::path project();

	/* shortcut: blocking reads, a silent endpoint hangs the test; use overlapped reads once that happens */
	class Client final {
	public:
		explicit Client(ref<const String> name_) {
			for (;;) {
				_pipe = CreateFileA(name_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
				if (_pipe != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY) {
					break;
				}

				WaitNamedPipeA(name_.c_str(), NMPWAIT_WAIT_FOREVER);
			}
		}

		Client(ref<const Client>) = delete;

		~Client() {
			CloseHandle(_pipe);
		}

	private:
		HANDLE _pipe = INVALID_HANDLE_VALUE;
		String _input;

	public:
		void send(StringView bytes_) const {
			auto written = DWORD {};
			EXPECT_TRUE(WriteFile(_pipe, bytes_.data(), static_cast<DWORD>(bytes_.size()), &written, nullptr));
		}

		void request(ref<const Request> request_) const {
			send(*writeRequest(request_));
		}

		[[nodiscard]] Reply reply() {
			char chunk[4096];
			auto bytes = DWORD {};
			while (_input.find('\n') == String::npos && ReadFile(_pipe, chunk, sizeof(chunk), &bytes, nullptr)) {
				_input.append(chunk, bytes);
			}

			const auto end = _input.find('\n') + 1;
			const auto parsed = parseReply(StringView { _input }.substr(0, end));
			_input.erase(0, end);
			EXPECT_TRUE(parsed.has_value());
			return parsed.has_value() ? *parsed : Reply {};
		}

		/* blocks until the editor ends the connection */
		[[nodiscard]] bool disconnected() const {
			char byte {};
			auto bytes = DWORD {};
			return not ReadFile(_pipe, &byte, 1, &bytes, nullptr);
		}

		[[nodiscard]] ErrorResult failure() {
			const auto received = reply();
			const auto* const result = std::get_if<ErrorResult>(&received.body);
			EXPECT_NE(result, nullptr);
			return result == nullptr ? ErrorResult {} : *result;
		}

		[[nodiscard]] String error() {
			const auto received = reply();
			const auto* const result = std::get_if<ErrorResult>(&received.body);
			return result == nullptr ? String { "no error" } : result->message;
		}

		[[nodiscard]] String connect() {
			request(Request { 1, ConnectParams { { "--name", "test" } } });
			const auto received = reply();
			const auto* const result = std::get_if<ConnectResult>(&received.body);
			EXPECT_NE(result, nullptr);
			return result == nullptr ? String {} : result->session;
		}
	};

	[[nodiscard]] Request ping(String session_);

	void expectPong(ref<Client> client_, String session_);
}

namespace hg::test {
	TEST(PipeEndpoint, SecondEndpointCannotTakeTheName) {

		auto first = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		auto second = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };

		ASSERT_TRUE(first.start().has_value());
		const auto result = second.start();
		ASSERT_FALSE(result.has_value());
		ASSERT_NE(result.error().code(), nullptr);
		EXPECT_EQ(result.error().code()->key, "pipe-name-taken");
	}

	TEST(PipeEndpoint, KeepsWorkingAfterBadFrames) {

		auto endpoint = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());

		auto client = Client { *pipeName(project()) };
		client.send("not json\n");
		EXPECT_EQ(client.failure().code, -32700);

		client.send(String(maxFrameBytes + 10, 'x'));
		EXPECT_EQ(client.error(), "the frame exceeds the size limit");
		client.send("tail of the large frame\n");

		expectPong(client, client.connect());
	}

	TEST(PipeEndpoint, UnknownTokenDoesNotCallTheHandler) {

		auto endpoint = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		PingFixture::calls = 0;

		auto client = Client { *pipeName(project()) };
		const auto token = client.connect();
		EXPECT_EQ(token.size(), 64u);

		client.request(ping(String(64, '0')));
		EXPECT_EQ(client.error(), "session unknown, run connect");
		EXPECT_EQ(PingFixture::calls, 0);
	}

	TEST(PipeEndpoint, KeepsWorkingAfterAClientLeavesBeforeTheReply) {

		auto held = std::function<void()> {};
		auto arrived = std::binary_semaphore { 0 };
		auto hold = true;
		auto endpoint = PipeEndpoint {
			project(),
			PingFixture::makeRegistry(),
			PingFixture::allow,
			[&](std::function<void()> work_) {
				if (not std::exchange(hold, false)) {
					work_();
					return;
				}

				held = std::move(work_);
				arrived.release();
			}
		};
		ASSERT_TRUE(endpoint.start().has_value());

		auto token = String {};
		{
			auto client = Client { *pipeName(project()) };
			token = client.connect();
			client.request(ping(token));
			arrived.acquire();
		}
		held();

		auto client = Client { *pipeName(project()) };
		expectPong(client, token);
	}

	TEST(PipeEndpoint, StopDoesNotWaitForDispatchedWork) {

		auto held = std::function<void()> {};
		auto arrived = std::binary_semaphore { 0 };
		auto endpoint = PipeEndpoint {
			project(),
			PingFixture::makeRegistry(),
			PingFixture::allow,
			[&](std::function<void()> work_) {
				held = std::move(work_);
				arrived.release();
			}
		};
		ASSERT_TRUE(endpoint.start().has_value());
		PingFixture::calls = 0;

		auto client = Client { *pipeName(project()) };
		client.request(ping(client.connect()));
		arrived.acquire();

		endpoint.stop();
		held();
		EXPECT_EQ(PingFixture::calls, 0);
	}

	TEST(PipeEndpoint, RefusesASecondConnectWhileOneWaits) {

		auto answer = std::function<void(bool)> {};
		auto asked = std::binary_semaphore { 0 };
		auto endpoint = PipeEndpoint {
			project(),
			PingFixture::makeRegistry(),
			[&](String, std::function<void(bool)> done_) {
				answer = std::move(done_);
				asked.release();
			},
			PingFixture::runAtOnce
		};
		ASSERT_TRUE(endpoint.start().has_value());

		auto client = Client { *pipeName(project()) };
		client.request(Request { 1, ConnectParams { { "--name", "first" } } });
		asked.acquire();
		client.request(Request { 2, ConnectParams { { "--name", "second" } } });
		EXPECT_EQ(client.error(), "another connect request is waiting for an answer");

		answer(false);
		EXPECT_EQ(client.error(), "the connect request was refused");
	}

	TEST(PipeEndpoint, RefusesTheNetworkForm) {

		auto endpoint = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());

		const auto name = *pipeName(project());
		const auto remote = String { R"(\\localhost)" } + name.substr(3);
		const auto handle = CreateFileA(
			remote.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			0,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr
		);
		EXPECT_EQ(handle, INVALID_HANDLE_VALUE);
		EXPECT_EQ(GetLastError(), static_cast<DWORD>(ERROR_ACCESS_DENIED));
		CloseHandle(handle);
	}

	TEST(PipeEndpoint, ReportsAnOutputAboveTheFrameLimit) {

		auto registry = PingFixture::makeRegistry();
		registry.add<floodCommand, runFlood>(PermissionLevel::eRead);
		auto endpoint = PipeEndpoint { project(), std::move(registry), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		auto client = Client { *pipeName(project()) };
		const auto token = client.connect();

		client.request(Request { 2, RunParams { token, { "flood" } } });
		const auto received = client.reply();

		const auto* const result = std::get_if<RunResult>(&received.body);
		ASSERT_NE(result, nullptr);
		EXPECT_EQ(result->exit, 1);
		EXPECT_EQ(result->out, "");
		EXPECT_NE(result->err.find("the message exceeds 1 MiB, use a smaller page"), String::npos) << result->err;
	}

	TEST(PipeEndpoint, AsksAgainAfterAClientLeavesDuringItsApproval) {

		auto held = std::function<void(bool)> {};
		auto asked = std::binary_semaphore { 0 };
		auto endpoint = PipeEndpoint {
			project(),
			PingFixture::makeRegistry(),
			[&](String, std::function<void(bool)> done_) {
				if (held) {
					done_(true);
					return;
				}

				held = std::move(done_);
				asked.release();
			},
			PingFixture::runAtOnce
		};
		ASSERT_TRUE(endpoint.start().has_value());
		{
			auto first = Client { *pipeName(project()) };
			first.request(Request { 1, ConnectParams { { "--name", "first" } } });
			asked.acquire();
		}

		auto second = Client { *pipeName(project()) };
		const auto token = second.connect();

		EXPECT_EQ(token.size(), 64u);
	}

	TEST(PipeEndpoint, DropsAClientThatSendsNothing) {

		auto endpoint = PipeEndpoint {
			project(),
			PingFixture::makeRegistry(),
			PingFixture::allow,
			PingFixture::runAtOnce,
			PipeEndpoint::defaultApprovalLimit,
			std::chrono::milliseconds { 2000 }
		};
		ASSERT_TRUE(endpoint.start().has_value());
		auto silent = Client { *pipeName(project()) };

		const auto dropped = silent.disconnected();

		EXPECT_TRUE(dropped);
		auto next = Client { *pipeName(project()) };
		expectPong(next, next.connect());
	}

	TEST(PipeEndpoint, ForwardsTheDiagnosticOfABadConnect) {

		auto endpoint = PipeEndpoint { project(), PingFixture::makeRegistry(), PingFixture::allow, PingFixture::runAtOnce };
		ASSERT_TRUE(endpoint.start().has_value());
		auto client = Client { *pipeName(project()) };

		client.request(Request { 1, ConnectParams { { "--nme", "x" } } });
		const auto received = client.reply();

		const auto* const result = std::get_if<RunResult>(&received.body);
		ASSERT_NE(result, nullptr);
		EXPECT_EQ(result->exit, 2);
		EXPECT_NE(result->err.find("--nme"), String::npos) << result->err;
	}
}

/**/

namespace {
	Result<cli::Outcome, diag::Diagnostic> runFlood(ref<const FloodArgs>, ref<CommandOutput> out_) {
		const auto cell = String(200, 'x');
		for (auto row = size_t { 0 }; row * cell.size() <= maxFrameBytes; ++row) {
			out_.addRow({ cell });
		}
		return cli::Outcome::eOk;
	}

	std::filesystem::path project() {
		const auto* const info = ::testing::UnitTest::GetInstance()->current_test_info();
		return std::filesystem::current_path() / std::format("agent-pipe-{}-{}", GetCurrentProcessId(), info->name());
	}

	Request ping(String session_) {
		return Request { 2, RunParams { std::move(session_), { "ping" } } };
	}

	void expectPong(ref<Client> client_, String session_) {
		client_.request(ping(std::move(session_)));
		const auto received = client_.reply();
		const auto* const result = std::get_if<RunResult>(&received.body);
		ASSERT_NE(result, nullptr);
		EXPECT_EQ(result->out, "id\npong\n") << result->err;
	}
}

#endif
