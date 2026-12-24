#include "pch.h"

/**/

#include <cstdio>

#ifndef _WIN32
#include <sys/wait.h>
#endif

/**/

#include "TempFile.hpp"

import Engine.Common;
import Engine.Observability;
import std;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		struct TempDir {
			std::filesystem::path path;

			TempDir() :
				path(std::filesystem::temp_directory_path() / std::format("hg_tool_trace_{:08x}", std::random_device {}())) {
				std::filesystem::create_directory(path);
			}

			~TempDir() {
				std::error_code ec {};
				std::filesystem::remove_all(path, ec);
			}

			[[nodiscard]] std::filesystem::path operator/(ref<const std::filesystem::path> name_) const {
				return path / name_;
			}
		};

		struct ToolRun {
			int exitCode;
			std::string out;
			std::string err;
		};

		/* Reads at most `limit_` bytes of the output and closes the pipe then. */
		ToolRun runTool(
			ref<const TempDir> dir_,
			ref<const Vector<std::filesystem::path>> args_,
			std::size_t limit_ = std::numeric_limits<std::size_t>::max()
		);

		void writeCapture(ref<const std::filesystem::path> path_, const u32 slices_ = 0u);
	}

	TEST(TraceToolProcess, StatsText) {
		const TempDir dir {};
		writeCapture(dir / "in.hgtrace");

		const auto run = runTool(dir, { "stats", dir / "in.hgtrace" });
		EXPECT_EQ(run.exitCode, 0);
		EXPECT_EQ(run.out, "intervals 2  p50 1.000 ms  p95 2.500 ms  p99 2.500 ms  max 2.500 ms\n");
		EXPECT_EQ(run.err, "");
	}

	TEST(TraceToolProcess, StatsJson) {
		const TempDir dir {};
		writeCapture(dir / "in.hgtrace");

		const auto run = runTool(dir, { "stats", dir / "in.hgtrace", "--format", "json" });
		EXPECT_EQ(run.exitCode, 0);
		EXPECT_EQ(run.out, "{\"intervals\":2,\"p50Ns\":1000000,\"p95Ns\":2500000,\"p99Ns\":2500000,\"maxNs\":2500000}\n");
	}

	TEST(TraceToolProcess, FailuresAndUsageErrors) {
		const TempDir dir {};

		// the exit code alone would also pass without the tool
		const auto missing = runTool(dir, { "stats", dir / "missing.hgtrace" });
		EXPECT_EQ(missing.exitCode, 1);
		EXPECT_NE(missing.err.find("OBS0005"), std::string::npos) << missing.err;
		EXPECT_EQ(runTool(dir, { "stats" }).exitCode, 2);
		EXPECT_EQ(runTool(dir, { "stats", "-" }).exitCode, 2);
	}

	TEST(TraceToolProcess, ConvertToFileAndStdoutAreIdentical) {
		const TempDir dir {};
		writeCapture(dir / "in.hgtrace", 4u);

		const auto file = runTool(dir, { "convert", dir / "in.hgtrace", dir / "out.json" });
		const auto piped = runTool(dir, { "convert", dir / "in.hgtrace", "-" });
		EXPECT_EQ(file.exitCode, 0);
		EXPECT_EQ(piped.exitCode, 0);
		EXPECT_FALSE(piped.out.empty());
		EXPECT_EQ(piped.out, readBytes(dir / "out.json"));
	}

	TEST(TraceToolProcess, NonAnsiFileName) {
		const TempDir dir {};
		const auto capture = dir / u8"trace_\u65E5\u672C.hgtrace";
		writeCapture(capture);

		const auto run = runTool(dir, { "stats", capture });
		EXPECT_EQ(run.exitCode, 0) << run.err;
	}

	TEST(TraceToolProcess, FailedConvertKeepsExistingOutput) {
		const TempDir dir {};
		std::ofstream { dir / "existing.json", std::ios::binary } << "keep me";

		const auto run = runTool(dir, { "convert", dir / "missing.hgtrace", dir / "existing.json" });
		EXPECT_EQ(run.exitCode, 1);
		EXPECT_NE(run.err.find("OBS0005"), std::string::npos) << run.err;
		EXPECT_EQ(readBytes(dir / "existing.json"), "keep me");
	}

	TEST(TraceToolProcess, ConvertOntoItsInputFails) {
		const TempDir dir {};
		writeCapture(dir / "in.hgtrace", 4u);
		std::filesystem::create_directory(dir / "sub");
		const auto capture = readBytes(dir / "in.hgtrace");

		for (const auto& out : { dir / "in.hgtrace", dir / "." / "in.hgtrace", dir / "sub" / ".." / "in.hgtrace" }) {
			const auto run = runTool(dir, { "convert", dir / "in.hgtrace", out });
			EXPECT_EQ(run.exitCode, 1);
			EXPECT_NE(run.err.find("same"), std::string::npos) << run.err;
			EXPECT_NE(run.err.find("in.hgtrace"), std::string::npos) << run.err;
			EXPECT_EQ(readBytes(dir / "in.hgtrace"), capture);
		}
	}

	TEST(TraceToolProcess, ReaderClosingEarlyFailsSilently) {
		const TempDir dir {};
		writeCapture(dir / "in.hgtrace", 20'000u);
		ASSERT_EQ(runTool(dir, { "convert", dir / "in.hgtrace", dir / "out.json" }).exitCode, 0);
		ASSERT_GT(std::filesystem::file_size(dir / "out.json"), 1uLL << 20uLL);

		const auto run = runTool(dir, { "convert", dir / "in.hgtrace", "-" }, 16uz);
		EXPECT_EQ(run.out.size(), 16uz);
		EXPECT_EQ(run.exitCode, 1);
		EXPECT_EQ(run.err, "");
	}

	/**/

	namespace {
		ToolRun runTool(ref<const TempDir> dir_, ref<const Vector<std::filesystem::path>> args_, const std::size_t limit_) {
			const auto errorFile = dir_ / "stderr.txt";
			const auto quoted = [](ref<const std::filesystem::path> value_) { return L"\"" + value_.wstring() + L"\""; };

			auto command = quoted(HG_TRACE_TOOL);
			for (const auto& arg : args_) {
				command += L" " + quoted(arg);
			}
			command += L" 2>" + quoted(errorFile);

			#ifdef _WIN32
			/* `cmd.exe` strips the outer pair of a command line which starts with a quote. */
			auto* const pipe = ::_wpopen((L"\"" + command + L"\"").c_str(), L"rb");
			#else
			auto* const pipe = ::popen(std::filesystem::path { command }.c_str(), "r");
			#endif
			if (pipe == nullptr) {
				return ToolRun { -1, {}, {} };
			}

			std::string out {};
			std::array<char, 4096uz> buffer {};
			while (out.size() < limit_) {
				const auto read = std::fread(buffer.data(), 1uz, std::min(buffer.size(), limit_ - out.size()), pipe);
				if (read == 0uz) {
					break;
				}

				out.append(buffer.data(), read);
			}

			#ifdef _WIN32
			const auto exitCode = ::_pclose(pipe);
			#else
			const auto status = ::pclose(pipe);
			const auto exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
			#endif
			return ToolRun { exitCode, std::move(out), readBytes(errorFile) };
		}

		void writeCapture(ref<const std::filesystem::path> path_, const u32 slices_) {
			constexpr ClockInfo clock { ClockKind::eTsc, 1'000'000'000uLL, 0uLL, 0uLL };
			const auto& site = registerSite("Tool.Process");
			const auto id = std::bit_cast<u64>(&site);

			Vector<Record> records {
				Record { 0uLL, 1uLL, 0uLL, 0u, RecordKind::eFrame },
				Record { 1'000'000uLL, 2uLL, 0uLL, 0u, RecordKind::eFrame },
				Record { 3'500'000uLL, 3uLL, 0uLL, 0u, RecordKind::eFrame }
			};
			for (auto i = 0u; i < slices_; ++i) {
				const auto begin = 4'000'000uLL + i * 1'000uLL;
				records.push_back(Record { begin, id, 0uLL, 0u, RecordKind::eBegin });
				records.push_back(Record { begin + 500uLL, id, 0uLL, 0u, RecordKind::eEnd });
			}

			auto writer = TraceWriter::open(path_, clock);
			ASSERT_TRUE(writer.has_value());
			writer->writeBlock(0u, records);
			writer->finish(100'000'000uLL, 0uLL);
			ASSERT_FALSE(writer->failed());
		}
	}
}
