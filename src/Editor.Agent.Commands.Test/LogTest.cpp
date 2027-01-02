#include "pch.h"

/**/

#include "TestLog.hpp"

import Editor.Agent;
import Editor.Agent.Commands;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace hg::test {
	TEST(AgentLog, ALineWithoutAHeaderTakesTheLevelAbove) {

		const auto file = writeTestLog(
			"agent-log-continuation.log",
			logLine("error", "first") + "of-the-error\r\n" + logLine("info", "second") + "of-the-info\r\n"
		);
		auto out = CommandOutput {};

		ASSERT_TRUE(writeLog(out, file, {}, { .level = LogLevel::eError }).has_value());

		const auto text = out.toText();
		EXPECT_NE(text.find("of-the-error"), String::npos) << text;
		EXPECT_EQ(text.find("of-the-info"), String::npos) << text;
	}

	TEST(AgentLog, TheContinuationOfADroppedLineIsDropped) {

		const auto file = writeTestLog(
			"agent-log-dropped-continuation.log",
			logLine("info", "C:/hidden/dir") + "tail-of-hidden\r\n" + logLine("info", "harmless")
		);
		const String secrets[] { "C:/hidden/dir" };
		auto out = CommandOutput {};

		ASSERT_TRUE(writeLog(out, file, secrets, {}).has_value());

		const auto text = out.toText();
		EXPECT_EQ(text.find("tail-of-hidden"), String::npos) << text;
		EXPECT_NE(text.find("harmless"), String::npos) << text;
		EXPECT_NE(text.find("2 lines dropped"), String::npos) << text;
	}

	TEST(AgentLog, ASecretMatchesWithAnySpellingOfItsSeparators) {

		const auto file = writeTestLog(
			"agent-log-separators.log",
			logLine("info", "at c:\\users\\somebody\\.cache") + logLine("info", "harmless")
		);
		const String trailing[] { "C:/Users/somebody/.cache/" };
		const String doubled[] { "C:\\\\Users//somebody\\\\.cache" };
		auto first = CommandOutput {};
		auto second = CommandOutput {};

		ASSERT_TRUE(writeLog(first, file, trailing, {}).has_value());
		ASSERT_TRUE(writeLog(second, file, doubled, {}).has_value());

		for (const auto& text : { first.toText(), second.toText() }) {
			EXPECT_EQ(text.find("somebody"), String::npos) << text;
			EXPECT_NE(text.find("harmless"), String::npos) << text;
		}
	}

	TEST(AgentLog, AnEmptySecretDropsNothing) {

		const auto file = writeTestLog("agent-log-empty-secret.log", logLine("info", "harmless"));
		const String secrets[] { "" };
		auto out = CommandOutput {};

		ASSERT_TRUE(writeLog(out, file, secrets, {}).has_value());

		const auto text = out.toText();
		EXPECT_NE(text.find("harmless"), String::npos) << text;
		EXPECT_EQ(text.find("lines dropped"), String::npos) << text;
	}
}
