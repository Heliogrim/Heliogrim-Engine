#include "pch.h"

/**/

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <Windows.h>
#else
#include <unistd.h>
#endif

import Engine.Cli;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::cli;
using namespace hg;

namespace hg::test {
	namespace {
		/* Removes the file on scope exit, also when an assertion returns early. */
		struct TempPath {
			explicit TempPath(const std::filesystem::path& name_) :
				path(std::filesystem::temp_directory_path() / std::format("hg_cli_{}_", processId())) {
				path += name_;
				std::filesystem::remove(path);
			}

			~TempPath() {
				std::error_code ec {};
				std::filesystem::remove(path, ec);
			}

			std::filesystem::path path;

			static int processId() {
				#if defined(_WIN32)
				return ::_getpid();
				#else
				return ::getpid();
				#endif
			}

			void fill(const StringView bytes_) const {
				std::ofstream out { path, std::ios::binary };
				out.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
			}

			String bytes() const {
				std::ifstream in { path, std::ios::binary };
				return String { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
			}
		};

		/* a `FILE*` that stands for a standard stream */
		struct File {
			File(const std::filesystem::path& path_, const ptr<const char> mode_) :
				handle(std::fopen(path_.string().c_str(), mode_)) {}

			explicit File(const ptr<std::FILE> handle_) :
				handle(handle_) {}

			~File() {
				if (handle != nullptr) {
					std::fclose(handle);
				}
			}

			ptr<std::FILE> handle;
		};

		/* the write end of a pipe nobody reads */
		File closedPipe();

		Result<Vector<u8>, engine::diag::Diagnostic> readFile(const std::filesystem::path& path_, const u64 maxBytes_);

		String asString(const Vector<u8>& bytes_);

		struct HelpArgs {
			bool quiet = false;
		};

		constexpr auto helpCommand = command<HelpArgs>("", "Help.", option<&HelpArgs::quiet>("quiet", "Quiet."));

		constexpr auto binaryBytes = StringView { "a\x1a" "b\r\nc\n\0d", 9 };

		template <typename Result_>
		StringView keyOf(const Result_& result_);
	}

	TEST(CliStream, FilesRoundTripEveryByte) {
		const auto file = TempPath { "roundtrip" };
		file.fill("an older and much longer content");

		auto output = Output::open({ file.path }, {});
		ASSERT_TRUE(output.has_value());
		EXPECT_EQ(keyOf(output->write(binaryBytes.substr(0, 4))), "ok");
		EXPECT_EQ(keyOf(output->write({})), "ok");
		EXPECT_EQ(keyOf(output->write(binaryBytes.substr(4))), "ok");
		EXPECT_EQ(keyOf(output->finish()), "ok");
		EXPECT_EQ(file.bytes(), binaryBytes);

		const auto read = readFile(file.path, 1024);
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(asString(*read), binaryBytes);
	}

	TEST(CliStream, StandardStreamsBecomeBinary) {
		const auto file = TempPath { "standard" };

		{
			const auto out = File { file.path, "w" };
			ASSERT_NE(out.handle, nullptr);

			auto output = Output::open({ {}, true }, { nullptr, out.handle, nullptr });
			ASSERT_TRUE(output.has_value());
			EXPECT_EQ(keyOf(output->write(binaryBytes)), "ok");
			EXPECT_EQ(keyOf(output->finish()), "ok");

			// flushed, and still open for its owner
			EXPECT_EQ(file.bytes(), binaryBytes);
			EXPECT_GE(std::fputc('!', out.handle), 0);
		}
		EXPECT_EQ(file.bytes(), String { binaryBytes } + '!');

		file.fill(binaryBytes);
		const auto in = File { file.path, "r" };
		ASSERT_NE(in.handle, nullptr);

		{
			auto input = Input::open({ {}, true }, { in.handle, nullptr, nullptr });
			ASSERT_TRUE(input.has_value());
			const auto read = input->readAll(1024);
			ASSERT_TRUE(read.has_value());
			EXPECT_EQ(asString(*read), binaryBytes);
		}
		// not closed with the `Input`
		EXPECT_EQ(std::fseek(in.handle, 0, SEEK_SET), 0);
		EXPECT_EQ(std::fgetc(in.handle), 'a');
	}

	TEST(CliStream, AbsentStandardStreamFailsToOpen) {
		EXPECT_EQ(keyOf(Input::open({ {}, true }, {})), "open-failed");
		EXPECT_EQ(keyOf(Output::open({ {}, true }, {})), "open-failed");
	}

	TEST(CliStream, ReadLimit) {
		const auto file = TempPath { "limit" };

		file.fill("1234");
		EXPECT_EQ(keyOf(readFile(file.path, 4)), "ok");
		EXPECT_EQ(keyOf(readFile(file.path, std::numeric_limits<u64>::max())), "ok");
		file.fill("12345");
		EXPECT_EQ(keyOf(readFile(file.path, 4)), "input-too-large");
		EXPECT_EQ(keyOf(readFile(file.path, 0)), "input-too-large");

		// the rest of a rejected input is not a shorter input
		auto rejected = Input::open({ file.path }, {});
		ASSERT_TRUE(rejected.has_value());
		EXPECT_EQ(keyOf(rejected->readAll(4)), "input-too-large");
		EXPECT_EQ(keyOf(rejected->readAll(4)), "read-failed");

		// across several chunks
		const auto large = String(200'000, 'x');
		file.fill(large);
		const auto read = readFile(file.path, large.size());
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(asString(*read), large);
		EXPECT_EQ(keyOf(readFile(file.path, large.size() - 1)), "input-too-large");
		EXPECT_EQ(keyOf(readFile(file.path, 65'536)), "input-too-large");
	}

	TEST(CliStream, EmptyInput) {
		const auto file = TempPath { "empty" };
		file.fill({});

		for (const auto limit : { u64 { 0 }, u64 { 16 } }) {
			const auto read = readFile(file.path, limit);
			ASSERT_TRUE(read.has_value());
			EXPECT_TRUE(read->empty());
		}
	}

	#if defined(_WIN32)
	TEST(CliStream, ReadErrorAfterSomeData) {
		const auto file = TempPath { "locked" };
		file.fill(String(200'000, 'x'));

		const auto lock = ::CreateFileW(
			file.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr
		);
		ASSERT_NE(lock, INVALID_HANDLE_VALUE);
		// reading into the locked range fails, what comes before it does not
		EXPECT_NE(::LockFile(lock, 150'000, 0, 16, 0), FALSE);

		EXPECT_EQ(keyOf(readFile(file.path, 1'000'000)), "read-failed");
		::CloseHandle(lock);
	}
	#endif

	TEST(CliStream, MissingFileAndDirectory) {
		const auto missing = TempPath { "missing" };
		EXPECT_EQ(keyOf(Input::open({ missing.path }, {})), "open-failed");
		EXPECT_EQ(keyOf(Output::open({ missing.path / "below" }, {})), "open-failed");

		const auto directory = std::filesystem::temp_directory_path();
		const auto read = keyOf(readFile(directory, 16));
		EXPECT_TRUE(read == "open-failed" || read == "read-failed") << read;
		EXPECT_EQ(keyOf(Output::open({ directory }, {})), "open-failed");
	}

	TEST(CliStream, PathsInMessagesAreEscapedUtf8) {
		const auto missing = TempPath { u8"\u65E5\u672C\x1b[2J" };

		const auto input = Input::open({ missing.path }, {});
		ASSERT_FALSE(input.has_value());
		const auto& message = input.error().message();
		EXPECT_NE(message.find("\xE6\x97\xA5\xE6\x9C\xAC\\x1B[2J"), String::npos) << message;
		EXPECT_EQ(message.find('\x1b'), String::npos);

#if defined(_WIN32)
		const auto lone = TempPath { L"\xD800" };
		const auto refused = Input::open({ lone.path }, {});
		ASSERT_FALSE(refused.has_value());
		EXPECT_EQ(refused.error().message(), "could not open a file whose name is not valid Unicode");
#endif
	}

	TEST(CliStream, QuotedPath) {
		EXPECT_EQ(quoted({ u8"a b" }), "'a b'");

#if defined(_WIN32)
		EXPECT_EQ(quoted({ L"\xD800" }), "a file whose name is not valid Unicode");
#endif
	}

	TEST(CliStream, NonAsciiPathOpens) {
		const auto file = TempPath { u8"\u65E5\u672C" };

		auto output = Output::open({ file.path }, {});
		ASSERT_TRUE(output.has_value());
		EXPECT_EQ(keyOf(output->write("text")), "ok");
		EXPECT_EQ(keyOf(output->finish()), "ok");

		const auto read = readFile(file.path, 16);
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(asString(*read), "text");
	}

	TEST(CliStream, ClosedPipe) {
		// ignores SIGPIPE where there is one
		static_cast<void>(Streams::standard());

		// below the buffer size the flush fails, above it the write does
		for (const auto size : { size_t { 4 }, size_t { 1 } << 20 }) {
			const auto pipe = closedPipe();
			ASSERT_NE(pipe.handle, nullptr);

			auto output = Output::open({ {}, true }, { nullptr, pipe.handle, nullptr });
			ASSERT_TRUE(output.has_value());

			const auto written = keyOf(output->write(String(size, 'x')));
			EXPECT_EQ(written, size > 4 ? "output-closed" : "ok");
			if (size > 4) {
				EXPECT_EQ(keyOf(output->write("more")), "output-closed");
			}
			EXPECT_EQ(keyOf(output->finish()), "output-closed");
			EXPECT_EQ(keyOf(output->finish()), "write-failed");
		}
	}

	TEST(CliStream, BufferedTextForAClosedPipeFailsTheOpenAsClosed) {
		static_cast<void>(Streams::standard());
		const auto pipe = closedPipe();
		ASSERT_NE(pipe.handle, nullptr);
		ASSERT_GE(std::fputs("x", pipe.handle), 0);

		EXPECT_EQ(keyOf(Output::open({ {}, true }, { nullptr, pipe.handle, nullptr })), "output-closed");
	}

	TEST(CliStream, HelpIntoAClosedPipeFailsSilently) {
		static_cast<void>(Streams::standard());
		const auto pipe = closedPipe();
		ASSERT_NE(pipe.handle, nullptr);
		const auto errors = TempPath { "help_err" };
		{
			const auto err = File { errors.path, "wb" };
			ASSERT_NE(err.handle, nullptr);

			const auto parsed = parseCommandLine(
				Vector<StringView> { "--help" }, "demo", helpCommand, Streams { nullptr, pipe.handle, err.handle }
			);
			ASSERT_FALSE(parsed.has_value());
			EXPECT_EQ(parsed.error(), 1);
		}
		EXPECT_EQ(errors.bytes(), "");
	}

	TEST(CliStream, FailedWriteFailsTheFinish) {
		const auto file = TempPath { "readonly" };
		file.fill("kept");
		const auto readOnly = File { file.path, "rb" };
		ASSERT_NE(readOnly.handle, nullptr);

		auto output = Output::open({ {}, true }, { nullptr, readOnly.handle, nullptr });
		ASSERT_TRUE(output.has_value());
		EXPECT_EQ(keyOf(output->write("text")), "write-failed");
		EXPECT_EQ(keyOf(output->finish()), "write-failed");
	}

	TEST(CliStream, NothingAfterFinish) {
		const auto file = TempPath { "finished" };

		auto output = Output::open({ file.path }, {});
		ASSERT_TRUE(output.has_value());
		EXPECT_EQ(keyOf(output->finish()), "ok");
		EXPECT_EQ(keyOf(output->finish()), "write-failed");
		EXPECT_EQ(keyOf(output->write("late")), "write-failed");
		EXPECT_EQ(keyOf(output->write({})), "write-failed");
		EXPECT_TRUE(file.bytes().empty());
	}

	TEST(CliStream, UnfinishedOutputClosesItsFile) {
		const auto file = TempPath { "unfinished" };

		{
			auto output = Output::open({ file.path }, {});
			ASSERT_TRUE(output.has_value());
			EXPECT_EQ(keyOf(output->write("text")), "ok");
		}
		EXPECT_EQ(file.bytes(), "text");
		// an open file cannot be removed on Windows
		EXPECT_TRUE(std::filesystem::remove(file.path));
	}

	TEST(CliStream, MovesTransferTheFile) {
		const auto file = TempPath { "moved" };

		auto output = Output::open({ file.path }, {});
		ASSERT_TRUE(output.has_value());
		auto moved = std::move(*output);
		EXPECT_EQ(keyOf(output->write("lost")), "write-failed");
		EXPECT_EQ(keyOf(output->finish()), "write-failed");

		auto& alias = moved;
		moved = std::move(alias);
		EXPECT_EQ(keyOf(moved.write("kept")), "ok");
		EXPECT_EQ(keyOf(moved.finish()), "ok");

		auto input = Input::open({ file.path }, {});
		ASSERT_TRUE(input.has_value());
		auto taken = std::move(*input);
		EXPECT_EQ(keyOf(input->readAll(16)), "read-failed");

		auto& same = taken;
		taken = std::move(same);
		const auto read = taken.readAll(16);
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(asString(*read), "kept");
	}

	/**/

	namespace {
		File closedPipe() {
			int ends[2] {};
			#if defined(_WIN32)
			if (::_pipe(ends, 4096, _O_BINARY) != 0) {
				return File { static_cast<ptr<std::FILE>>(nullptr) };
			}

			::_close(ends[0]);
			return File { ::_fdopen(ends[1], "wb") };
			#else
			if (::pipe(ends) != 0) {
				return File { static_cast<ptr<std::FILE>>(nullptr) };
			}

			::close(ends[0]);
			return File { ::fdopen(ends[1], "wb") };
			#endif
		}

		Result<Vector<u8>, engine::diag::Diagnostic> readFile(const std::filesystem::path& path_, const u64 maxBytes_) {
			auto input = Input::open({ path_ }, {});
			if (not input.has_value()) {
				return Unexpected<engine::diag::Diagnostic> { input.error() };
			}

			return input->readAll(maxBytes_);
		}

		String asString(const Vector<u8>& bytes_) {
			return String { bytes_.begin(), bytes_.end() };
		}

		template <typename Result_>
		StringView keyOf(const Result_& result_) {
			return result_.has_value() ? StringView { "ok" } : result_.error().code()->key;
		}
	}
}
