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
