#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <AclAPI.h>
#include <sddl.h>
#endif

import Editor.Agent.Protocol;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine::diag;
using namespace hg;

#if defined(_WIN32)

namespace {
	using Clock = std::chrono::steady_clock;

	constexpr auto exitFailed = 1;
	constexpr auto connectLimit = std::chrono::seconds { 2 };
	constexpr auto replyLimit = std::chrono::seconds { 30 };
	/* longer than the editor waits for the user, so an unanswered request reports the refusal */
	constexpr auto connectReplyLimit = connectApprovalLimit + std::chrono::seconds { 5 };

	void print(const DWORD stream_, StringView text_);

	[[nodiscard]] int fail(const StringView key_, const StringView message_);

	[[nodiscard]] int nothingSent(const StringView reason_);

	[[nodiscard]] String toUtf8Argument(const ptr<const wchar_t> text_);

	struct Pipe {
		HANDLE handle = INVALID_HANDLE_VALUE;
		String name;
		/* of an open that failed for another reason than a missing pipe */
		DWORD error = ERROR_SUCCESS;
	};

	/* The pipe of the working directory or of the closest parent that has an editor */
	[[nodiscard]] Pipe openPipe();

	[[nodiscard]] bool ownedByThisUser(const HANDLE pipe_);

	[[nodiscard]] Opt<std::filesystem::path> sessionFile(const StringView pipeName_);

	/* waits for one overlapped call, cancels it at the deadline */
	[[nodiscard]] bool complete(
		const HANDLE pipe_,
		ref<OVERLAPPED> overlapped_,
		const BOOL started_,
		const Clock::time_point deadline_,
		ref<DWORD> bytes_
	);

	[[nodiscard]] int run(ref<const Vector<String>> arguments_);
}

int wmain(int argc_, ptr<ptr<wchar_t>> argv_) {

	auto arguments = Vector<String> {};
	for (auto i = 1; i < argc_; ++i) {
		arguments.emplace_back(toUtf8Argument(argv_[i]));
	}

	return run(std::move(arguments));
}

/**/

namespace {
	void print(const DWORD stream_, StringView text_) {
		const auto handle = GetStdHandle(stream_);
		auto written = DWORD {};
		while (
			not text_.empty() &&
			WriteFile(handle, text_.data(), static_cast<DWORD>(text_.size()), &written, nullptr) &&
			written > 0
		) {
			text_.remove_prefix(written);
		}
	}

	[[nodiscard]] int fail(const StringView key_, const StringView message_) {
		const auto code = key_ == "nothing-sent" ? codes::agt("nothing-sent") :
			key_ == "outcome-unknown" ? codes::agt("outcome-unknown") : codes::agt("refused");
		const Diagnostic diagnostic = Diagnostic::error(code, String { message_ });
		print(STD_ERROR_HANDLE, render(diagnostic) + '\n');
		return exitFailed;
	}

	[[nodiscard]] int nothingSent(const StringView reason_) {
		return fail("nothing-sent", std::format("nothing was sent: {}", reason_));
	}

	[[nodiscard]] String toUtf8Argument(const ptr<const wchar_t> text_) {
		const auto size = WideCharToMultiByte(CP_UTF8, 0, text_, -1, nullptr, 0, nullptr, nullptr);
		auto result = String(static_cast<size_t>(std::max(size, 1)), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text_, -1, result.data(), size, nullptr, nullptr);
		result.pop_back();
		return result;
	}

	[[nodiscard]] Pipe openPipe() {
		const auto deadline = Clock::now() + connectLimit;
		auto error = std::error_code {};
		const auto start = std::filesystem::current_path(error);

		for (;;) {
			for (auto directory = start; not directory.empty(); directory = directory.parent_path()) {
				auto name = pipeName(directory);
				if (name.has_value()) {
					const auto handle = CreateFileA(
						name->c_str(),
						GENERIC_READ | GENERIC_WRITE,
						0,
						nullptr,
						OPEN_EXISTING,
						FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
						nullptr
					);
					if (handle != INVALID_HANDLE_VALUE) {
						return { handle, std::move(*name) };
					}

					/* this editor exists, a parent must not take its place */
					const auto failure = GetLastError();
					if (failure == ERROR_PIPE_BUSY) {
						break;
					}

					if (failure != ERROR_FILE_NOT_FOUND) {
						return { INVALID_HANDLE_VALUE, {}, failure };
					}
				}
				if (directory == directory.parent_path()) {
					break;
				}
			}

			if (Clock::now() >= deadline) {
				return {};
			}

			Sleep(50);
		}
	}

	[[nodiscard]] bool ownedByThisUser(const HANDLE pipe_) {
		const auto user = currentUserSid();
		auto* owner = PSID {};
		auto* descriptor = PSECURITY_DESCRIPTOR {};
		if (
			not user.has_value() ||
			GetSecurityInfo(
				pipe_,
				SE_KERNEL_OBJECT,
				OWNER_SECURITY_INFORMATION,
				&owner,
				nullptr,
				nullptr,
				nullptr,
				&descriptor
			) != ERROR_SUCCESS
		) {
			return false;
		}

		auto text = LPSTR {};
		const auto same = ConvertSidToStringSidA(owner, &text) && *user == text;
		LocalFree(text);
		LocalFree(descriptor);
		return same;
	}

	[[nodiscard]] Opt<std::filesystem::path> sessionFile(const StringView pipeName_) {
		wchar_t folder[MAX_PATH] {};
		const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH);
		if (size == 0 || size >= MAX_PATH) {
			return {};
		}

		const auto leaf = pipeName_.substr(pipeName_.rfind('\\') + 1);
		return std::filesystem::path { folder } / L"Heliogrim" / L"Agent" / (String { leaf } + ".session");
	}

	[[nodiscard]] bool complete(
		const HANDLE pipe_,
		ref<OVERLAPPED> overlapped_,
		const BOOL started_,
		const Clock::time_point deadline_,
		ref<DWORD> bytes_
	) {
		if (not started_ && GetLastError() != ERROR_IO_PENDING) {
			return false;
		}

		const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline_ - Clock::now());
		const auto timeout = static_cast<DWORD>(std::max<s64>(left.count(), 0));
		if (WaitForSingleObject(overlapped_.hEvent, timeout) != WAIT_OBJECT_0) {
			CancelIoEx(pipe_, &overlapped_);
		}
		return GetOverlappedResult(pipe_, &overlapped_, &bytes_, TRUE);
	}

	[[nodiscard]] int run(ref<const Vector<String>> arguments_) {
		const auto connecting = not arguments_.empty() && arguments_.front() == "connect";
		const auto pipe = openPipe();
		if (pipe.error != ERROR_SUCCESS) {
			return nothingSent(std::format("the pipe of the editor cannot be opened, error {}", pipe.error));
		}

		if (pipe.handle == INVALID_HANDLE_VALUE) {
			return nothingSent("no editor is running for this folder or one of its parents");
		}

		if (not ownedByThisUser(pipe.handle)) {
			return nothingSent("the pipe of this project belongs to another user");
		}

		const auto file = sessionFile(pipe.name);
		if (not file.has_value()) {
			return nothingSent("LOCALAPPDATA is not set");
		}

		auto request = Request { 1, ConnectParams {} };
		if (connecting) {
			request.params = ConnectParams { { arguments_.begin() + 1, arguments_.end() } };

		} else {
			auto stream = std::ifstream { *file, std::ios::binary };
			auto token = String {};
			if (not (stream >> token)) {
				return nothingSent("session unknown, run connect");
			}

			request.params = RunParams { std::move(token), arguments_ };
		}

		const auto frame = writeRequest(request);
		if (not frame.has_value()) {
			return nothingSent(frame.error().message());
		}

		auto overlapped = OVERLAPPED {};
		overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		const auto deadline = Clock::now() + (connecting ? connectReplyLimit : replyLimit);
		auto bytes = DWORD {};

		const auto sent = WriteFile(pipe.handle, frame->data(), static_cast<DWORD>(frame->size()), nullptr, &overlapped);
		if (not complete(pipe.handle, overlapped, sent, deadline, bytes)) {
			return nothingSent("the request could not be written");
		}

		auto input = String {};
		auto chunk = std::array<char, 64 * 1024> {};
		while (input.find('\n') == String::npos && input.size() <= maxFrameBytes) {
			const auto received = ReadFile(
				pipe.handle,
				chunk.data(),
				static_cast<DWORD>(chunk.size()),
				nullptr,
				&overlapped
			);
			if (not complete(pipe.handle, overlapped, received, deadline, bytes)) {
				break;
			}

			input.append(chunk.data(), bytes);
		}

		const auto reply = parseReply(StringView { input }.substr(0, input.find('\n') + 1));
		if (input.find('\n') == String::npos || not reply.has_value()) {
			return fail("outcome-unknown", "no reply from the editor, the outcome is unknown");
		}

		if (const auto* const error = std::get_if<ErrorResult>(&reply->body)) {
			return fail("refused", std::format("refused: {}", error->message));
		}

		if (const auto* const result = std::get_if<RunResult>(&reply->body)) {
			print(STD_OUTPUT_HANDLE, result->out);
			print(STD_ERROR_HANDLE, result->err);
			return result->exit;
		}

		auto error = std::error_code {};
		std::filesystem::create_directories(file->parent_path(), error);
		auto stream = std::ofstream { *file, std::ios::binary | std::ios::trunc };
		stream << std::get<ConnectResult>(reply->body).session;
		if (not stream.flush()) {
			return fail("refused", "connected, but the session could not be stored");
		}

		print(STD_OUTPUT_HANDLE, "connected\n");
		return 0;
	}
}

#else

int main() {
	std::println(stderr, "Heliogrim-Tool.Agent needs Windows");
	return 1;
}

#endif
