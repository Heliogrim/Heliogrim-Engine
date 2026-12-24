#include "pch.h"

/**/

#include <cstdio>
#include <span>

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::cli;
using namespace hg;

namespace diag = hg::engine::diag;

namespace hg::test {
	namespace {
		struct StatsArgs {
			u32 top = 3;
			bool findings = false;
			bool fail = false;
			bool closed = false;
		};

		struct CheckArgs {
			bool strict = false;
		};

		constexpr auto statsCommand = command<StatsArgs>(
			"stats",
			"Frame time percentiles.",
			option<&StatsArgs::top>("top", "Rows to show.", clamped(1, 10)),
			option<&StatsArgs::findings>("findings", "Report findings."),
			option<&StatsArgs::fail>("fail", "Fail."),
			option<&StatsArgs::closed>("closed", "Close the output.")
		);

		constexpr auto checkCommand = command<CheckArgs>(
			"check",
			"Validate a capture.",
			option<&CheckArgs::strict>("strict", "Be strict.")
		);

		// used with `parseCommandLine` only
		constexpr auto singleCommand = command<CheckArgs>(
			"",
			"One command.",
			option<&CheckArgs::strict>("strict", "Be strict.")
		);

		int statsCalls = 0;
		u32 statsTop = 0;

		Result<Outcome, diag::Diagnostic> runStats(ref<const StatsArgs> args_, ref<const Streams> streams_);

		Result<Outcome, diag::Diagnostic> runCheck(ref<const CheckArgs>, ref<const Streams>);

		// instantiates the overload for `main`, which would use the real streams
		[[maybe_unused]] int instantiateMain(int argc_, ptr<ptr<char>> argv_);

		struct Capture {
			std::FILE* handle = std::tmpfile();

			Capture() = default;

			Capture(const Capture&) = delete;

			~Capture() {
				std::fclose(handle);
			}

			[[nodiscard]] String text() const {
				std::fflush(handle);
				std::rewind(handle);

				auto result = String {};
				for (auto c = std::fgetc(handle); c != EOF; c = std::fgetc(handle)) {
					result.push_back(static_cast<char>(c));
				}
				return result;
			}
		};

		/* a stream every write fails on */
		struct ReadOnly {
			std::FILE* handle = nullptr;

			ReadOnly() {
				#ifdef _WIN32
				handle = std::fopen("NUL", "rb");
				#else
				handle = std::fopen("/dev/null", "rb");
				#endif
			}

			ReadOnly(const ReadOnly&) = delete;

			~ReadOnly() {
				std::fclose(handle);
			}
		};

		struct Ran {
			int code;
			String out;
			String err;
		};

		Ran dispatch(const Vector<StringView> tokens_);

		String commandList();

		void expect(ref<const Ran> ran_, const int code_, const StringView out_, const StringView err_);
	}

	TEST(CliRun, ExitCodeFollowsTheHandler) {
		expect(dispatch({ "stats" }), 0, "", "ran\n");
		expect(dispatch({ "stats", "--findings" }), 1, "", "ran\n");
		expect(dispatch({ "check" }), 0, "", "");
		expect(dispatch({ "stats", "--fail" }), 1, "", "ran\nerror[CLI0016]: could not read the capture\n");
		expect(dispatch({ "stats", "--closed" }), 1, "", "ran\n");
	}

	TEST(CliRun, BadUsageDoesNotReachTheHandler) {
		expect(
			dispatch({ "stats", "--tpo=1" }),
			2,
			"",
			"error[CLI0002]: unknown option `--tpo`\n  = note: did you mean `--top`?\nTry 'demo stats --help'.\n"
		);
		EXPECT_EQ(statsCalls, 0);
	}

	TEST(CliRun, NoTokensListsTheCommands) {
		expect(dispatch({}), 2, "", commandList());
	}

	TEST(CliRun, UnknownFirstToken) {
		expect(
			dispatch({ "stat" }),
			2,
			"",
			"error[CLI0001]: unknown command `stat`\n  = note: did you mean `stats`?\nTry 'demo --help'.\n"
		);
		expect(dispatch({ "" }), 2, "", "error[CLI0001]: unknown command ``\nTry 'demo --help'.\n");
		expect(dispatch({ "=" }), 2, "", "error[CLI0001]: unknown command `=`\nTry 'demo --help'.\n");
		expect(dispatch({ "--" }), 2, "", "error[CLI0002]: unknown option `--`\nTry 'demo --help'.\n");
		expect(dispatch({ "-", "stats" }), 2, "", "error[CLI0002]: unknown option `-`\nTry 'demo --help'.\n");
		expect(dispatch({ "--top=1" }), 2, "", "error[CLI0002]: unknown option `--top=1`\nTry 'demo --help'.\n");
		EXPECT_EQ(statsCalls, 0);
	}

	TEST(CliRun, HostileTokenIsEscaped) {
		expect(
			dispatch({ "\x1b[2J\xff" }),
			2,
			"",
			"error[CLI0001]: unknown command `\\x1B[2J\\xFF`\nTry 'demo --help'.\n"
		);
	}

	TEST(CliRun, HelpBeforeACommandListsTheCommands) {
		expect(dispatch({ "--help" }), 0, commandList(), "");
		expect(dispatch({ "-h" }), 0, commandList(), "");
		expect(dispatch({ "--help", "stats" }), 0, commandList(), "");
		expect(dispatch({ "stat", "--help" }), 0, commandList(), "");
		expect(dispatch({ "--bad", "-h" }), 0, commandList(), "");
	}

	TEST(CliRun, HelpAfterACommandShowsItsHelp) {
		const auto help = helpText("demo", statsCommand);
		expect(dispatch({ "stats", "--help" }), 0, help, "");
		expect(dispatch({ "stats", "-h" }), 0, help, "");
		expect(dispatch({ "stats", "--bad", "--help" }), 0, help, "");
		EXPECT_EQ(statsCalls, 0);

		const auto late = dispatch({ "stats", "--", "--help" });
		EXPECT_EQ(late.code, 2);
		EXPECT_EQ(late.out, "");
		EXPECT_NE(late.err.find("`--help`"), String::npos);
	}

	TEST(CliRun, ClampedValueWarnsBeforeTheHandler) {
		const auto ran = dispatch({ "stats", "--top=99" });

		EXPECT_EQ(ran.code, 0);
		EXPECT_EQ(ran.out, "");
		EXPECT_TRUE(ran.err.starts_with("warning[CLI0012]: ")) << ran.err;
		EXPECT_TRUE(ran.err.ends_with("\nran\n")) << ran.err;
		EXPECT_EQ(statsTop, 10U);
	}

	TEST(CliRun, FailingHelpOutputExitsWithOne) {
		const ReadOnly out {};
		const Capture err {};

		for (const auto& tokens : { Vector<StringView> { "--help" }, Vector<StringView> { "stats", "--help" } }) {
			EXPECT_EQ(run(tokens, "demo", Streams { nullptr, out.handle, err.handle }, on<statsCommand, runStats>), 1);
		}
		EXPECT_TRUE(err.text().starts_with("error[CLI0018]: ")) << err.text();
	}

	TEST(CliRun, FailingStderrKeepsTheExitCode) {
		const Capture out {};
		const ReadOnly err {};
		const auto streams = Streams { nullptr, out.handle, err.handle };

		EXPECT_EQ(run(Vector<StringView> {}, "demo", streams, on<checkCommand, runCheck>), 2);
		EXPECT_EQ(run(Vector<StringView> { "nope" }, "demo", streams, on<checkCommand, runCheck>), 2);
		EXPECT_EQ(out.text(), "");
	}

	TEST(CliRun, TokensOfDropsTheProgram) {
		EXPECT_TRUE(tokensOf(0, nullptr).empty());

		char program[] = "demo";
		char first[] = "stats";
		ptr<char> argv[] = { program, first };
		EXPECT_EQ(tokensOf(2, argv), (Vector<StringView> { "stats" }));
	}

	TEST(CliParseCommandLine, ReturnsArgumentsOrTheExitCode) {
		const Capture out {};
		const Capture err {};
		const auto streams = Streams { nullptr, out.handle, err.handle };

		const auto parsed = parseCommandLine(Vector<StringView> { "--strict" }, "demo", singleCommand, streams);
		ASSERT_TRUE(parsed.has_value());
		EXPECT_TRUE(parsed->args().strict);
		EXPECT_EQ(err.text(), "");

		const auto bad = parseCommandLine(Vector<StringView> { "x" }, "demo", singleCommand, streams);
		ASSERT_FALSE(bad.has_value());
		EXPECT_EQ(bad.error(), 2);
		EXPECT_TRUE(err.text().ends_with("\nTry 'demo --help'.\n")) << err.text();
		EXPECT_EQ(out.text(), "");
	}

	TEST(CliParseCommandLine, HelpExitsWithZero) {
		const Capture out {};
		const Capture err {};
		const auto streams = Streams { nullptr, out.handle, err.handle };

		const auto parsed = parseCommandLine(Vector<StringView> { "--help" }, "demo", singleCommand, streams);
		ASSERT_FALSE(parsed.has_value());
		EXPECT_EQ(parsed.error(), 0);
		EXPECT_EQ(out.text(), helpText("demo", singleCommand));
		EXPECT_EQ(err.text(), "");
	}

	/**/

	namespace {
		Result<Outcome, diag::Diagnostic> runStats(ref<const StatsArgs> args_, ref<const Streams> streams_) {
			++statsCalls;
			statsTop = args_.top;
			std::fputs("ran\n", streams_.err);

			if (args_.fail) {
				return Unexpected<diag::Diagnostic> {
					diag::Diagnostic::error(codes::cli("read-failed"), "could not read the capture")
				};
			}

			if (args_.closed) {
				return Unexpected<diag::Diagnostic> {
					diag::Diagnostic::error(codes::cli("output-closed"), "closed")
				};
			}

			return args_.findings ? Outcome::eFindings : Outcome::eOk;
		}

		Result<Outcome, diag::Diagnostic> runCheck(ref<const CheckArgs>, ref<const Streams>) {
			return Outcome::eOk;
		}

		int instantiateMain(int argc_, ptr<ptr<char>> argv_) {
			return run(argc_, argv_, "demo", on<statsCommand, runStats>, on<checkCommand, runCheck>);
		}

		Ran dispatch(const Vector<StringView> tokens_) {
			const Capture out {};
			const Capture err {};

			statsCalls = 0;
			const auto code = run(
				tokens_,
				"demo",
				Streams { nullptr, out.handle, err.handle },
				on<statsCommand, runStats>,
				on<checkCommand, runCheck>
			);
			return { code, out.text(), err.text() };
		}

		String commandList() {
			const CommandInfo commands[] = {
				{ statsCommand.name, statsCommand.help },
				{ checkCommand.name, checkCommand.help }
			};
			return helpText("demo", commands);
		}

		void expect(ref<const Ran> ran_, const int code_, const StringView out_, const StringView err_) {
			EXPECT_EQ(ran_.code, code_);
			EXPECT_EQ(ran_.out, out_);
			EXPECT_EQ(ran_.err, err_);
		}
	}
}
