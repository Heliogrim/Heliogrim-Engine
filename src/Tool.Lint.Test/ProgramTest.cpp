#include "pch.h"

/**/

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>

#ifndef _WIN32
#include <sys/wait.h>
#endif

import Engine.Common;

using namespace hg;

namespace {
	/* the working directory of the test and of the started program */
	struct WorkDir {
	public:
		[[nodiscard]] WorkDir() :
			previous(std::filesystem::current_path()),
			path(
				std::filesystem::temp_directory_path() /
				std::format("hg_tool_lint_{:08x}", std::random_device {}())
			) {
			std::filesystem::create_directories(path);
			std::filesystem::current_path(path);
		}

		~WorkDir() {
			auto ec = std::error_code {};
			std::filesystem::current_path(previous, ec);
			std::filesystem::remove_all(path, ec);
		}

	public:
		std::filesystem::path previous;
		std::filesystem::path path;
	};

	struct ToolRun {
		int exitCode = -1;
		String out;
		String err;
	};

	void writeText(const std::filesystem::path& path_, const StringView text_);

	[[nodiscard]] String readText(const std::filesystem::path& path_);

	/* `arguments_` are shell syntax in ASCII */
	[[nodiscard]] ToolRun runTool(const StringView arguments_);
}

namespace hg::test {
	TEST(LintProgram, ACleanFileExitsWithZero) {
		const auto dir = WorkDir {};
		writeText("clean.cpp", "int value = 0;\n");

		const auto run = runTool("check clean.cpp");

		EXPECT_EQ(run.exitCode, 0) << run.err;
		EXPECT_EQ(run.out, "0 findings\n");
	}

	TEST(LintProgram, FindingsExitWithOneInTheOrderOfPathAndLine) {
		const auto dir = WorkDir {};
		std::filesystem::create_directories("src");
		writeText("src/b.cpp", "int b = 0; \n");
		writeText("src/a.cpp", "int a = 0; \nint c = 0; \n");

		const auto run = runTool("check src src/a.cpp");

		EXPECT_EQ(run.exitCode, 1) << run.err;
		const auto first = run.out.find("src/a.cpp:1:");
		const auto second = run.out.find("src/a.cpp:2:");
		const auto third = run.out.find("src/b.cpp:1:");
		ASSERT_NE(third, String::npos) << run.out;
		EXPECT_LT(first, second);
		EXPECT_LT(second, third);
		EXPECT_NE(run.out.find("3 findings: trailing-whitespace 3\n"), String::npos) << run.out;
	}

	TEST(LintProgram, BadUsageExitsWithTwo) {
		const auto dir = WorkDir {};

		EXPECT_EQ(runTool("check").exitCode, 2);
		EXPECT_EQ(runTool("check --format=xml a.cpp").exitCode, 2);

		const auto run = runTool("check");
		EXPECT_NE(run.err.find("Try 'Heliogrim-Tool.Linter check --help'."), String::npos) << run.err;
	}

	TEST(LintProgram, AFailureIsNamedAndTheOtherFilesAreChecked) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "/* open");
		writeText("b.cpp", "int b = 0; \n");

		const auto run = runTool("check gone.cpp a.cpp b.cpp");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.err.find("gone.cpp"), String::npos) << run.err;
		EXPECT_NE(run.err.find("a.cpp"), String::npos) << run.err;
		EXPECT_NE(run.out.find("b.cpp:1:"), String::npos) << run.out;
	}

	TEST(LintProgram, JsonGoesToStandardOutputAndTheCountsToStandardError) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0;\n");

		const auto run = runTool("check --format=json a.cpp");

		EXPECT_EQ(run.exitCode, 0);
		EXPECT_EQ(run.out, "[]\n");
		EXPECT_TRUE(run.err.starts_with("0 findings")) << run.err;
	}

	TEST(LintProgram, RulesAreListed) {
		const auto dir = WorkDir {};

		const auto run = runTool("rules");

		EXPECT_EQ(run.exitCode, 0) << run.err;
		EXPECT_NE(run.out.find("trailing-whitespace\t"), String::npos) << run.out;
	}

	/**/

	TEST(LintProgram, TheListIsReadFromStandardInputAndDeletedFilesAreSkipped) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		writeText("list.txt", "gone.cpp\r\n\na.cpp\r\nnotes.txt\n");

		const auto run = runTool("check --files-from=- < list.txt");

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_NE(run.out.find("a.cpp:1:"), String::npos) << run.out;
		EXPECT_NE(run.err.find("2 listed path(s) do not exist"), String::npos) << run.err;
	}

	TEST(LintProgram, AListWithoutAnExistingPathIsAFailure) {
		const auto dir = WorkDir {};
		writeText("list.txt", "gone.cpp\nlost.cpp\n");

		const auto run = runTool("check --files-from=list.txt");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.err.find("2 listed path(s) do not exist"), String::npos) << run.err;
		EXPECT_NE(run.err.find("--diff-filter=d"), String::npos) << run.err;
	}

	TEST(LintProgram, AQuotedOrInvalidLineOfAListIsAFailureAndTheRestIsChecked) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		writeText("list.txt", "\"q\\303.cpp\"\n\xFF.cpp\na.cpp\n");

		const auto run = runTool("check --files-from=list.txt");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.out.find("a.cpp:1:"), String::npos) << run.out;
		EXPECT_NE(run.err.find("line 1"), String::npos) << run.err;
		EXPECT_NE(run.err.find("core.quotePath=off"), String::npos) << run.err;
		EXPECT_NE(run.err.find("line 2"), String::npos) << run.err;
	}

	TEST(LintProgram, AZeroByteInAListFailsTheWholeList) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		writeText("list.txt", StringView { "a.cpp\nb.cpp\0c.cpp\0", 18uz });

		const auto run = runTool("check --files-from=list.txt");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_EQ(run.out, "0 findings\n");
		EXPECT_NE(run.err.find("separate paths by line ends, not by zero bytes"), String::npos) << run.err;
	}

	TEST(LintProgram, AnUnreadableListIsAFailure) {
		const auto dir = WorkDir {};

		const auto run = runTool("check --files-from=gone.txt");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.err.find("gone.txt"), String::npos) << run.err;
	}

	TEST(LintProgram, AByteOrderMarkOfAListIsNoPartOfAPath) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0;\n");
		writeText("list.txt", "\xEF\xBB\xBF" "a.cpp\n");

		const auto run = runTool("check --files-from=list.txt");

		EXPECT_EQ(run.exitCode, 0) << run.err;
		EXPECT_EQ(run.err, "");
	}

	/**/

	TEST(LintProgram, AWrittenBaselineAllowsTheFindingsItCounts) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");

		EXPECT_EQ(runTool("check a.cpp --baseline=base.txt --write-baseline").exitCode, 0);
		EXPECT_EQ(readText("base.txt"), "1\ttrailing-whitespace\ta.cpp\tint a = 0;\n");
		EXPECT_FALSE(std::filesystem::exists("base.txt.tmp"));

		EXPECT_EQ(runTool("check a.cpp --baseline=base.txt").exitCode, 0);

		// only the new line, wherever the known one moved to
		writeText("a.cpp", "int b = 0; \n\n\tint a = 0; \n");
		const auto more = runTool("check a.cpp --baseline=base.txt");
		EXPECT_EQ(more.exitCode, 1);
		EXPECT_TRUE(more.out.starts_with("a.cpp:1:")) << more.out;
		EXPECT_NE(more.out.find("\n1 finding"), String::npos) << more.out;

		writeText("a.cpp", "int a = 0;\n");
		const auto fewer = runTool("check a.cpp --baseline=base.txt");
		EXPECT_EQ(fewer.exitCode, 0);
		EXPECT_NE(fewer.out.find("can be tightened"), String::npos) << fewer.out;
	}

	TEST(LintProgram, ABaselineIsNotWrittenAfterAFailure) {
		const auto dir = WorkDir {};
		writeText("base.txt", "kept\n");

		EXPECT_EQ(runTool("check gone.cpp --baseline=base.txt --write-baseline").exitCode, 1);
		EXPECT_EQ(readText("base.txt"), "kept\n");
		EXPECT_EQ(runTool("check a.cpp --write-baseline").exitCode, 2);
	}

	TEST(LintProgram, AnExistingTemporaryFileIsUntouched) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		writeText("base.txt.tmp", "mine\n");

		EXPECT_EQ(runTool("check a.cpp --baseline=base.txt --write-baseline").exitCode, 0);
		EXPECT_EQ(readText("base.txt.tmp"), "mine\n");
	}

	TEST(LintProgram, AnUnwritableBaselineKeepsItsContent) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		writeText("base.txt", "kept\n");
		std::filesystem::permissions("base.txt", std::filesystem::perms::owner_read);

		const auto run = runTool("check a.cpp --baseline=base.txt --write-baseline");
		std::filesystem::permissions("base.txt", std::filesystem::perms::owner_all);

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_EQ(readText("base.txt"), "kept\n");
		// the source, the baseline and the captured standard error
		EXPECT_EQ(std::distance(std::filesystem::directory_iterator { "." }, {}), 3);
	}

	TEST(LintProgram, ARuleWhichDidNotRunCannotTightenTheBaseline) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0;\n");
		writeText("base.txt", "1\tconst-parameter\ta.cpp\tint a = 0;\n");

		const auto run = runTool("check a.cpp --baseline=base.txt");

		EXPECT_EQ(run.exitCode, 0) << run.err;
		EXPECT_EQ(run.out, "0 findings\n");
	}

	TEST(LintProgram, AllRulesAreComparedWithABaseline) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "void f(int a_);\n");
		// a byte order mark is no part of the first line, `\r` none of a line
		writeText("base.txt", "\xEF\xBB\xBF" "1\tconst-parameter\ta.cpp\tvoid f(int a_);\r\n");

		const auto run = runTool("check a.cpp --all --baseline=base.txt");

		EXPECT_EQ(run.exitCode, 0) << run.err;
		EXPECT_EQ(run.out, "0 findings\n");
	}

	TEST(LintProgram, ABaselineWhichCannotBeUsedIsAFailure) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0;\n");
		writeText("bad.txt", "no baseline\n");

		const auto missing = runTool("check a.cpp --baseline=gone.txt");
		EXPECT_EQ(missing.exitCode, 1);
		EXPECT_NE(missing.err.find("gone.txt"), String::npos) << missing.err;

		const auto malformed = runTool("check a.cpp --baseline=bad.txt");
		EXPECT_EQ(malformed.exitCode, 1);
		EXPECT_NE(malformed.err.find("line 1"), String::npos) << malformed.err;
	}

	TEST(LintProgram, ABaselineCannotNameAFileOutsideTheWorkingDirectory) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a = 0; \n");
		std::filesystem::create_directories("inner");
		std::filesystem::current_path("inner");

		const auto run = runTool("check ../a.cpp --baseline=base.txt --write-baseline");

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_FALSE(std::filesystem::exists("base.txt"));
	}

	/**/

	TEST(LintProgram, FormatShowsARemovedLastLineAndFails) {
		const auto dir = WorkDir {};
		for (const auto text : { "int a;\n   ", "  \n \n", "int a;\n\t\n\t" }) {
			writeText("a.cpp", text);

			const auto run = runTool("format a.cpp");

			EXPECT_EQ(run.exitCode, 1) << text << run.err;
			EXPECT_NE(run.out.find("\n-"), String::npos) << text << run.out;
			EXPECT_EQ(readText("a.cpp"), text);
		}
	}

	TEST(LintProgram, FormatOnlyShowsTheChangesWithoutWrite) {
		const auto dir = WorkDir {};
		const auto text = String { "void f() {\n\tif (a) return;\n\tg();\n}\nint b; \nint c;" };
		writeText("a.cpp", text);
		const auto time = std::filesystem::last_write_time("a.cpp");

		const auto run = runTool("format a.cpp");

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_EQ(
			run.out,
			"a.cpp:3\n+\n"
			"a.cpp:5\n-int b; \n+int b;\n"
			"a.cpp:6\n-int c;\n\\ no newline at end of file\n+int c;\n"
		);
		EXPECT_EQ(readText("a.cpp"), text);
		EXPECT_EQ(std::filesystem::last_write_time("a.cpp"), time);
	}

	TEST(LintProgram, FormatWritesOnceAndThenHasNothingToDo) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "\xEF\xBB\xBFint a = 0; \r\n");
		writeText("list.txt", "a.cpp\ngone.cpp\n");

		const auto first = runTool("format --files-from=list.txt --write");
		EXPECT_EQ(first.exitCode, 0) << first.err;
		EXPECT_EQ(readText("a.cpp"), "\xEF\xBB\xBFint a = 0;\r\n");
		const auto time = std::filesystem::last_write_time("a.cpp");

		const auto second = runTool("format a.cpp --write");
		EXPECT_EQ(second.exitCode, 0) << second.err;
		EXPECT_EQ(second.out, "");
		EXPECT_EQ(std::filesystem::last_write_time("a.cpp"), time);
		EXPECT_EQ(runTool("format a.cpp").exitCode, 0);
	}

	TEST(LintProgram, FormatLeavesARejectedFileAndGoesOn) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a; \n/* open");
		writeText("b.cpp", "int b; \n");

		const auto run = runTool("format a.cpp b.cpp --write");

		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.err.find("a.cpp"), String::npos) << run.err;
		EXPECT_EQ(readText("a.cpp"), "int a; \n/* open");
		EXPECT_EQ(readText("b.cpp"), "int b;\n");
	}

	TEST(LintProgram, FormatLeavesAReadOnlyFile) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a; \n");
		std::filesystem::permissions("a.cpp", std::filesystem::perms::owner_read);

		const auto run = runTool("format a.cpp --write");
		std::filesystem::permissions("a.cpp", std::filesystem::perms::owner_all);

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_EQ(readText("a.cpp"), "int a; \n");
		// the source and the captured standard error
		EXPECT_EQ(std::distance(std::filesystem::directory_iterator { "." }, {}), 2);
	}

	TEST(LintProgram, FormatLeavesAFileWithASecondHardLink) {
		const auto dir = WorkDir {};
		writeText("a.cpp", "int a; \n");
		std::filesystem::create_hard_link("a.cpp", "b.cpp");

		const auto run = runTool("format a.cpp --write");

		EXPECT_EQ(run.exitCode, 1) << run.err;
		EXPECT_EQ(readText("a.cpp"), "int a; \n");
		EXPECT_EQ(std::filesystem::hard_link_count("b.cpp"), 2u);
	}

	TEST(LintProgram, FormatWithoutInputIsBadUsage) {
		const auto dir = WorkDir {};

		const auto run = runTool("format --write");

		EXPECT_EQ(run.exitCode, 2);
		EXPECT_NE(run.err.find("Try 'Heliogrim-Tool.Linter format --help'."), String::npos) << run.err;
	}

	TEST(LintProgram, APathOverTheOldLimitIsCheckedAndFormatted) {
#ifndef _WIN32
		GTEST_SKIP() << "only Windows limits the length of a path";
#else
		// a long path reaches a long-path aware program only if the system switch is on
		const auto enabled = std::system(
			"reg query HKLM\\SYSTEM\\CurrentControlSet\\Control\\FileSystem /v LongPathsEnabled 2>nul"
			" | findstr 0x1 >nul"
		);
		if (enabled != 0) {
			GTEST_SKIP() << "`LongPathsEnabled` is off, the system refuses paths over 260 characters";
		}

		const auto dir = WorkDir {};
		auto shown = std::filesystem::path { "deep" };
		for (auto i = 0; i < 6; ++i) {
			shown /= std::string(50uz, 'd');
		}

		// the test has no long-path manifest: it needs the prefix
		const auto root = std::filesystem::path { LR"(\\?\)" + (dir.path / "deep").wstring() };
		const auto deep = std::filesystem::path { LR"(\\?\)" + (dir.path / shown).make_preferred().wstring() };
		std::filesystem::create_directories(deep);
		writeText(deep / "a.cpp", "int a = 0; \n");

		const auto checked = runTool("check deep");
		const auto written = runTool("format deep --write");
		const auto result = readText(deep / "a.cpp");

		auto ec = std::error_code {};
		std::filesystem::remove_all(root, ec);

		EXPECT_EQ(checked.exitCode, 1) << checked.err;
		EXPECT_NE(checked.out.find("a.cpp:1:"), String::npos) << checked.out;
		EXPECT_EQ(written.exitCode, 0) << written.err;
		EXPECT_EQ(result, "int a = 0;\n");
#endif
	}
}

/**/

namespace {
	void writeText(const std::filesystem::path& path_, const StringView text_) {
		std::ofstream { path_, std::ios::binary } << text_;
	}

	String readText(const std::filesystem::path& path_) {
		auto file = std::ifstream { path_, std::ios::binary };
		return String { std::istreambuf_iterator<char> { file }, {} };
	}

	ToolRun runTool(const StringView arguments_) {
		const auto command = std::format("\"{}\" {} 2>stderr.txt", HG_LINT_TOOL, arguments_);

		#ifdef _WIN32
		// `cmd /c` strips the outer pair of quotes
		const auto pipe = ::_popen(std::format("\"{}\"", command).c_str(), "rb");
		#else
		const auto pipe = ::popen(command.c_str(), "r");
		#endif

		auto run = ToolRun {};
		if (pipe == nullptr) {
			return run;
		}

		Array<char, 4096uz> buffer {};
		for (auto read = std::fread(buffer.data(), 1uz, buffer.size(), pipe); read > 0uz;
			read = std::fread(buffer.data(), 1uz, buffer.size(), pipe)) {
			run.out.append(buffer.data(), read);
		}

		#ifdef _WIN32
		run.exitCode = ::_pclose(pipe);
		#else
		const auto status = ::pclose(pipe);
		run.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
		#endif

		run.err = readText("stderr.txt");
		return run;
	}
}
