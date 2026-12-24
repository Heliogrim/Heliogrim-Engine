module;

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <format>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <Windows.h>
#else
#include <csignal>
#endif

#include <Engine.Common/String/Utf8String.hpp>

module Engine.Cli;

import Engine.Common;
import Engine.Diagnostics;

import :Text;

using namespace hg::engine::cli;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] ptr<std::FILE> openFile(ref<const std::filesystem::path> path_, const bool write_) noexcept;

	/* no newline translation and no end at a Ctrl-Z */
	[[nodiscard]] bool makeBinary(const ptr<std::FILE> file_) noexcept;

	/* so that a failure which sets neither does not report an older one */
	void clearError() noexcept;

	/* only meaningful directly after a failed write */
	[[nodiscard]] bool isPipeClosed() noexcept;

	[[nodiscard]] diag::Diagnostic writeFailure(const bool pipeClosed_, const StringView name_);
}

/**/

String hg::engine::cli::quoted(ref<const std::filesystem::path> path_) {
	const auto utf8 = toUtf8(path_);
	if (not utf8.has_value()) {
		return "a file whose name is not valid Unicode";
	}

	return std::format("'{}'", escaped(toByteString(*utf8)));
}

Streams Streams::standard() noexcept {
	#if not defined(_WIN32)
	// a closed pipe has to be an error of the write, not the end of the process
	std::signal(SIGPIPE, SIG_IGN);
	#endif
	return { stdin, stdout, stderr };
}

/**/

Input::Input(mref<FileHandle> file_, mref<String> name_) noexcept :
	_file(std::move(file_)),
	_name(std::move(name_)) {}

Result<Vector<u8>, diag::Diagnostic> Input::readAll(const u64 maxBytes_) {
	if (_file == nullptr) {
		return diag::Diagnostic::error(codes::cli("read-failed"), "could not read a closed input");
	}

	auto bytes = Vector<u8> {};
	u8 chunk[16 * 1024];

	while (true) {
		// never more than one byte past the limit, which tells that there is more
		const u64 remaining = maxBytes_ - bytes.size();
		const auto wanted = remaining < sizeof(chunk) ? static_cast<size_t>(remaining) + 1 : sizeof(chunk);
		const auto count = std::fread(chunk, 1, wanted, _file.get());

		if (count > remaining) {
			// a later read must not return the rest as if it were the whole input
			_file.reset();
			return diag::Diagnostic::error(
				codes::cli("input-too-large"),
				std::format("{} is larger than {} bytes", _name, maxBytes_)
			);
		}

		bytes.insert(bytes.end(), chunk, chunk + count);

		if (count < wanted) {
			if (std::ferror(_file.get()) != 0) {
				return diag::Diagnostic::error(codes::cli("read-failed"), std::format("could not read {}", _name));
			}

			return bytes;
		}
	}
}

Result<Input, diag::Diagnostic> Input::open(ref<const InputPath> path_, ref<const Streams> streams_) {
	auto name = path_.standard ? String { "standard input" } : quoted(path_.path);
	auto file = path_.standard ?
		FileHandle { streams_.in, FileCloser { false } } :
		FileHandle { openFile(path_.path, false), FileCloser { true } };

	if (file == nullptr || (path_.standard && not makeBinary(file.get()))) {
		return diag::Diagnostic::error(codes::cli("open-failed"), std::format("could not open {}", name));
	}

	return Input { std::move(file), std::move(name) };
}

/**/

Output::Output(mref<FileHandle> file_, mref<String> name_) noexcept :
	_file(std::move(file_)),
	_name(std::move(name_)) {}

Result<void, diag::Diagnostic> Output::write(const StringView text_) {
	if (_file == nullptr) {
		return Unexpected<diag::Diagnostic> {
			diag::Diagnostic::error(codes::cli("write-failed"), "could not write to a closed output")
		};
	}

	if (_failure.has_value()) {
		return Unexpected<diag::Diagnostic> { *_failure };
	}

	if (text_.empty()) {
		return {};
	}

	clearError();
	if (std::fwrite(text_.data(), 1, text_.size(), _file.get()) != text_.size() || std::ferror(_file.get()) != 0) {
		_failure = writeFailure(isPipeClosed(), _name);
		return Unexpected<diag::Diagnostic> { *_failure };
	}

	return {};
}

Result<void, diag::Diagnostic> Output::finish() {
	if (_file == nullptr) {
		return Unexpected<diag::Diagnostic> {
			diag::Diagnostic::error(codes::cli("write-failed"), "could not finish a closed output")
		};
	}

	if (not _failure.has_value()) {
		clearError();
		if (std::fflush(_file.get()) != 0 || std::ferror(_file.get()) != 0) {
			_failure = writeFailure(isPipeClosed(), _name);
		}
	}

	if (_file.get_deleter().owned) {
		clearError();
		if (std::fclose(_file.release()) != 0 && not _failure.has_value()) {
			_failure = writeFailure(isPipeClosed(), _name);
		}
	}
	_file.reset();

	if (_failure.has_value()) {
		return Unexpected<diag::Diagnostic> { *_failure };
	}

	return {};
}

Result<Output, diag::Diagnostic> Output::open(ref<const OutputPath> path_, ref<const Streams> streams_) {
	auto name = path_.standard ? String { "standard output" } : quoted(path_.path);
	auto file = path_.standard ?
		FileHandle { streams_.out, FileCloser { false } } :
		FileHandle { openFile(path_.path, true), FileCloser { true } };

	// text which is still buffered leaves in the mode it was written in
	if (path_.standard && file != nullptr) {
		clearError();
		if (std::fflush(file.get()) != 0) {
			return Unexpected<diag::Diagnostic> { writeFailure(isPipeClosed(), name) };
		}
	}

	if (file == nullptr || (path_.standard && not makeBinary(file.get()))) {
		return diag::Diagnostic::error(codes::cli("open-failed"), std::format("could not open {}", name));
	}

	return Output { std::move(file), std::move(name) };
}

/**/

namespace {
	ptr<std::FILE> openFile(ref<const std::filesystem::path> path_, const bool write_) noexcept {
		#if defined(_WIN32)
		return ::_wfopen(path_.c_str(), write_ ? L"wb" : L"rb");
		#else
		return std::fopen(path_.c_str(), write_ ? "wb" : "rb");
		#endif
	}

	bool makeBinary([[maybe_unused]] const ptr<std::FILE> file_) noexcept {
		#if defined(_WIN32)
		return ::_setmode(::_fileno(file_), _O_BINARY) != -1;
		#else
		return true;
		#endif
	}

	void clearError() noexcept {
		errno = 0;
		#if defined(_WIN32)
		::SetLastError(ERROR_SUCCESS);
		#endif
	}

	bool isPipeClosed() noexcept {
		const auto error = errno;
		#if defined(_WIN32)
		const auto systemError = ::GetLastError();
		return error == EPIPE || systemError == ERROR_BROKEN_PIPE || systemError == ERROR_NO_DATA;
		#else
		return error == EPIPE;
		#endif
	}

	diag::Diagnostic writeFailure(const bool pipeClosed_, const StringView name_) {
		if (pipeClosed_) {
			return diag::Diagnostic::error(codes::cli("output-closed"), std::format("the reader of {} closed it", name_));
		}

		return diag::Diagnostic::error(codes::cli("write-failed"), std::format("could not write {}", name_));
	}
}
