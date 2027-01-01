#include "pch.h"

/**/

import Editor.Agent.Protocol;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace hg::test {
	TEST(Frame, RequestRoundTrip) {

		const auto sent = Request { 7u, RunParams { "ab12", { "find", "--name", "a\"b\\c\n\t\x01\xC3\xA4", "" } } };
		const auto line = writeRequest(sent);
		ASSERT_TRUE(line.has_value());
		EXPECT_EQ(line->find('\n'), line->size() - 1);

		const auto read = parseRequest(*line);
		ASSERT_TRUE(read.has_value()) << engine::diag::render(read.error());
		EXPECT_EQ(read->id, 7u);
		EXPECT_EQ(std::get<RunParams>(read->params).session, "ab12");
		EXPECT_EQ(std::get<RunParams>(read->params).argv, std::get<RunParams>(sent.params).argv);

		const auto connect = parseRequest(*writeRequest(Request { 1u, ConnectParams { { "--name", "agent" } } }));
		ASSERT_TRUE(connect.has_value());
		EXPECT_EQ(std::get<ConnectParams>(connect->params).argv, (Vector<String> { "--name", "agent" }));
	}

	TEST(Frame, ReplyRoundTrip) {

		const auto run = parseReply(*writeReply(Reply { 3u, RunResult { 2, "a\tb\n", "" } }));
		ASSERT_TRUE(run.has_value()) << engine::diag::render(run.error());
		EXPECT_EQ(run->id, 3u);
		EXPECT_EQ(std::get<RunResult>(run->body).exit, 2);
		EXPECT_EQ(std::get<RunResult>(run->body).out, "a\tb\n");
		EXPECT_EQ(std::get<RunResult>(run->body).err, "");

		const auto connect = parseReply(*writeReply(Reply { 4u, ConnectResult { "cd" } }));
		ASSERT_TRUE(connect.has_value());
		EXPECT_EQ(connect->id, 4u);
		EXPECT_EQ(std::get<ConnectResult>(connect->body).session, "cd");

		const auto error = parseReply(*writeReply(Reply { {}, ErrorResult { -32700, "bad" } }));
		ASSERT_TRUE(error.has_value()) << engine::diag::render(error.error());
		EXPECT_FALSE(error->id.has_value());
		EXPECT_EQ(std::get<ErrorResult>(error->body).code, -32700);
		EXPECT_EQ(std::get<ErrorResult>(error->body).message, "bad");
	}

	TEST(Frame, BrokenRequestsGiveADiagnostic) {

		const auto large = String(maxFrameBytes + 1, ' ');
		const std::pair<StringView, StringView> cases[] {
			{ "", "malformed-frame" },
			{ "nonsense", "malformed-frame" },
			{ "{\"jsonrpc\":\"2.0\",", "malformed-frame" },
			{ "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"run\",\"params\":{\"argv\":[", "malformed-frame" },
			{ "[1,2]", "malformed-frame" },
			{ large, "frame-too-large" },
			{ R"({"jsonrpc":"2.0","method":"run"})", "missing-field" },
			{ R"({"jsonrpc":"2.0","id":1,"method":"run","params":{"argv":[]}})", "missing-field" },
			{ R"({"jsonrpc":"2.0","id":"1","method":"run"})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":-1,"method":"run"})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":1,"method":"run","params":4})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":1,"method":"run","params":{"session":"a","argv":"x"}})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":1,"method":"run","params":{"session":"a","argv":[{}]}})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":1,"method":"quit"})", "unknown-method" }
		};

		for (const auto& [line, key] : cases) {
			const auto read = parseRequest(line);
			ASSERT_FALSE(read.has_value()) << line.substr(0, 128);
			EXPECT_EQ(read.error().code()->key, key) << line.substr(0, 128);
		}
	}

	TEST(Frame, BrokenRepliesGiveADiagnostic) {

		const std::pair<StringView, StringView> cases[] {
			{ R"({"jsonrpc":"2.0","id":1})", "missing-field" },
			{ R"({"jsonrpc":"2.0","id":1,"result":{"exit":"0","out":"","err":""}})", "wrong-type" },
			{ R"({"jsonrpc":"2.0","id":"1","result":{"session":"a"}})", "wrong-type" },
		};

		for (const auto& [line, key] : cases) {
			const auto read = parseReply(line);

			ASSERT_FALSE(read.has_value()) << line;
			ASSERT_NE(read.error().code(), nullptr);
			EXPECT_EQ(read.error().code()->key, key) << line;
		}
	}

	TEST(Frame, AnIdAboveTheSignedRangeRoundTrips) {

		constexpr auto id = std::numeric_limits<u64>::max();

		const auto request = parseRequest(*writeRequest(Request { id, ConnectParams {} }));
		const auto reply = parseReply(*writeReply(Reply { id, ConnectResult { "cd" } }));

		ASSERT_TRUE(request.has_value()) << engine::diag::render(request.error());
		ASSERT_TRUE(reply.has_value()) << engine::diag::render(reply.error());
		EXPECT_EQ(request->id, id);
		EXPECT_EQ(reply->id, id);
	}

	TEST(Frame, DeepNestingGivesADiagnostic) {

		const auto line = String(maxFrameBytes - 10, '[') + '\n';

		const auto read = parseRequest(line);

		EXPECT_FALSE(read.has_value());
	}

	TEST(Frame, ATooLargeReplyIsNotWritten) {
		const auto line = writeReply(Reply { 1u, RunResult { 0, String(maxFrameBytes, 'a'), "" } });
		ASSERT_FALSE(line.has_value());
		EXPECT_EQ(line.error().code()->key, "frame-too-large");
	}

	TEST(PipeName, IsTheSameForSpellingsOfOnePath) {

		const auto root = std::filesystem::temp_directory_path() / "HgAgentPipe";
		std::filesystem::create_directories(root / "sub");

		const auto expected = pipeName(root);
		ASSERT_TRUE(expected.has_value());
		EXPECT_TRUE(expected->starts_with(R"(\\.\pipe\heliogrim-agent-)"));

		EXPECT_EQ(*pipeName(root.parent_path() / "hGAGENTpIPE"), *expected);
		EXPECT_EQ(*pipeName(root / ""), *expected);
		EXPECT_EQ(*pipeName(root / "sub" / ".."), *expected);
		EXPECT_NE(*pipeName(root / "sub"), *expected);
		const auto empty = pipeName({});
		ASSERT_FALSE(empty.has_value());
		ASSERT_NE(empty.error().code(), nullptr);
		EXPECT_EQ(empty.error().code()->key, "project-path");

		std::filesystem::remove_all(root);
	}
}
