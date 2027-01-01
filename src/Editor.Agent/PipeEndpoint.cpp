#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <sddl.h>
#endif

/**/

#include "PipeEndpoint.hpp"

#include "CleanText.hpp"
#include "SessionTable.hpp"

import Editor.Agent.Protocol;
import Engine.Async;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import std;

using namespace hg::editor::agent;
using namespace hg::engine::diag;
using namespace hg::engine;
using namespace hg;

#if defined(_WIN32)

namespace {
	/* JSON-RPC error codes */
	constexpr auto errorParse = -32700;
	constexpr auto errorRequest = -32600;
	constexpr auto errorSession = -32001;
	constexpr auto errorRefused = -32002;

	constexpr auto chunkBytes = DWORD { 64 * 1024 };

	struct Call {
		u64 connection = 0;
		u64 id = 0;
		SessionNumber session {};
		String client;
		String command;
		std::chrono::steady_clock::time_point begun;
	};

	struct Finished {
		Call call;
		RunResult result;
	};

	struct Approval {
		u64 ticket = 0;
		Call call;
		std::chrono::steady_clock::time_point deadline;
	};

	/* what late outside work touches; outlives the endpoint */
	struct Shared {
		CommandRegistry registry;
		concurrent::SpinMutex mutex {};
		bool closed = false;
		ptr<async::AffineThread> thread = nullptr;
	};

	/* posts fn_ to the pipe thread unless the endpoint stopped */
	template <typename Fn_>
	void postBack(ref<const smr<Shared>> shared_, Fn_&& fn_);

	[[nodiscard]] bool isClosed(ref<const smr<Shared>> shared_);

	void logCall(ref<const Call> call_, const s32 exit_);
}

/* every member below `thread` is touched by the pipe thread only once it runs */
struct PipeEndpoint::State {
	State(
		std::filesystem::path projectRoot_,
		CommandRegistry registry_,
		ApprovalFunction approval_,
		DispatchFunction dispatch_,
		const std::chrono::milliseconds approvalLimit_,
		const std::chrono::milliseconds idleLimit_
	) :
		projectRoot(std::move(projectRoot_)),
		approval(std::move(approval_)),
		dispatch(std::move(dispatch_)),
		approvalLimit(approvalLimit_),
		idleLimit(idleLimit_),
		wake(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
		thread("Agent Pipe", [event = wake] { SetEvent(event); }),
		shared(make_smr<Shared>(std::move(registry_))) {
		shared->thread = &thread;
		in.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		out.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	}

	~State() {
		for (const auto handle : { current, next, wake, in.hEvent, out.hEvent }) {
			if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
				CloseHandle(handle);
			}
		}
	}

	std::filesystem::path projectRoot;
	ApprovalFunction approval;
	DispatchFunction dispatch;
	std::chrono::milliseconds approvalLimit;
	std::chrono::milliseconds idleLimit;
	HANDLE wake;
	async::AffineThread thread;
	smr<Shared> shared;

	String name;
	String security;

	/* `current` is served, `next` already exists so the name never vanishes */
	HANDLE current = INVALID_HANDLE_VALUE;
	HANDLE next = INVALID_HANDLE_VALUE;
	OVERLAPPED in {};
	OVERLAPPED out {};
	bool connecting = false;
	bool reading = false;
	bool writing = false;
	bool skipping = false;
	bool recreated = false;
	u64 connection = 0;
	/* dispatched calls of this connection without a reply */
	u32 outstanding = 0;
	std::chrono::steady_clock::time_point idleSince {};
	std::array<char, chunkBytes> chunk {};
	String input;
	String output;
	String queued;

	SessionTable sessions;
	Opt<Approval> pending;
	u64 tickets = 0;

	[[nodiscard]] HANDLE createInstance(const DWORD extraMode_) const {
		auto attributes = SECURITY_ATTRIBUTES { sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE };
		if (not ConvertStringSecurityDescriptorToSecurityDescriptorA(
			security.c_str(),
			SDDL_REVISION_1,
			&attributes.lpSecurityDescriptor,
			nullptr
		)) {
			return INVALID_HANDLE_VALUE;
		}

		const auto handle = CreateNamedPipeA(
			name.c_str(),
			PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | extraMode_,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
			2,
			chunkBytes,
			chunkBytes,
			0,
			&attributes
		);
		const auto error = GetLastError();
		LocalFree(attributes.lpSecurityDescriptor);
		SetLastError(error);
		return handle;
	}

	void run() {
		listen();
		for (;;) {
			thread.drain();
			if (thread.stopping()) {
				thread.drain();
				break;
			}

			wait();
		}
		cancel();
	}

	void wait() {
		HANDLE events[3] { wake };
		auto count = DWORD { 1 };
		if (connecting || reading) {
			events[count++] = in.hEvent;
		}
		if (writing) {
			events[count++] = out.hEvent;
		}

		auto timeout = INFINITE;
		auto wakeAt = Opt<std::chrono::steady_clock::time_point> {};
		if (pending.has_value()) {
			wakeAt.emplace(pending->deadline);
		}
		if (idling()) {
			const auto idleEnd = idleSince + idleLimit;
			wakeAt.emplace(wakeAt.has_value() ? std::min(*wakeAt, idleEnd) : idleEnd);
		}
		if (wakeAt.has_value()) {
			const auto left = std::chrono::ceil<std::chrono::milliseconds>(
				*wakeAt - std::chrono::steady_clock::now()
			);
			timeout = static_cast<DWORD>(std::max<s64>(left.count(), 0));
		}

		const auto signaled = WaitForMultipleObjects(count, events, FALSE, timeout);
		if (signaled > WAIT_OBJECT_0 && signaled < WAIT_OBJECT_0 + count) {
			events[signaled - WAIT_OBJECT_0] == in.hEvent ? onIn() : onOut();
		}

		if (pending.has_value() && std::chrono::steady_clock::now() >= pending->deadline) {
			answer(pending->ticket, false);
		}

		if (idling() && std::chrono::steady_clock::now() >= idleSince + idleLimit) {
			drop();
		}
	}

	/* a connected client that the editor owes nothing */
	[[nodiscard]] bool idling() const {
		return reading && not connecting && outstanding == 0 &&
			not (pending.has_value() && pending->call.connection == connection);
	}

	void listen() {
		connecting = false;
		if (ConnectNamedPipe(current, &in)) {
			connecting = true;
			return;
		}

		switch (GetLastError()) {
			case ERROR_IO_PENDING: connecting = true;
				break;
			case ERROR_PIPE_CONNECTED: onConnected();
				break;
			/* a client came and went before it was served */
			case ERROR_NO_DATA: drop();
				break;
			default: recreate(GetLastError());
				break;
		}
	}

	/* one fresh instance before giving up */
	void recreate(const DWORD error_) {
		if (std::exchange(recreated, true)) {
			::hg::Logger::warn("Agent pipe stopped listening, error {}", error_);
			return;
		}

		/* the new one first, so the name never vanishes */
		const auto broken = std::exchange(current, createInstance(0));
		CloseHandle(broken);
		listen();
	}

	void onConnected() {
		recreated = false;
		idleSince = std::chrono::steady_clock::now();
		if (next == INVALID_HANDLE_VALUE) {
			next = createInstance(0);
		}
		read();
	}

	void read() {
		reading = ReadFile(current, chunk.data(), chunkBytes, nullptr, &in) || GetLastError() == ERROR_IO_PENDING;
		if (not reading) {
			drop();
		}
	}

	void onIn() {
		auto bytes = DWORD {};
		const auto done = GetOverlappedResult(current, &in, &bytes, FALSE);
		if (connecting) {
			connecting = false;
			done ? onConnected() : drop();
			return;
		}

		reading = false;
		if (not done) {
			drop();
			return;
		}

		input.append(chunk.data(), bytes);
		const auto served = connection;
		consume();
		if (served == connection) {
			read();
		}
	}

	void consume() {
		const auto served = connection;
		for (auto end = input.find('\n'); served == connection && end != String::npos; end = input.find('\n')) {
			const auto line = input.substr(0, end + 1);
			input.erase(0, end + 1);
			if (not std::exchange(skipping, false)) {
				receive(line);
			}
		}

		if (served != connection) {
			return;
		}

		if (skipping) {
			input.clear();

		} else if (input.size() >= maxFrameBytes) {
			skipping = true;
			input.clear();
			fail({}, errorRequest, "the frame exceeds the size limit");
		}
	}

	void receive(const StringView line_) {
		auto request = parseRequest(line_);
		if (not request.has_value()) {
			fail({}, errorParse, request.error().message());
			return;
		}

		auto call = Call { connection, request->id, {}, {}, {}, std::chrono::steady_clock::now() };
		if (auto* const params = std::get_if<ConnectParams>(&request->params)) {
			const auto tokens = Vector<StringView> { params->argv.begin(), params->argv.end() };
			call.command = "connect";
			const auto name = CommandRegistry::parseConnect(tokens);
			if (not name.has_value()) {
				logCall(call, name.error().exit);
				send(Reply { call.id, name.error() });
				return;
			}

			connect(std::move(call), *name);

		} else {
			command(std::move(call), std::get<RunParams>(request->params));
		}
	}

	void connect(Call call_, const StringView clientName_) {
		call_.client = cleanText(clientName_);
		if (call_.client.empty()) {
			call_.client = defaultClientName;
		}

		if (pending.has_value()) {
			logCall(call_, 1);
			fail(call_.id, errorRefused, "another connect request is waiting for an answer");
			return;
		}

		const auto ticket = ++tickets;
		auto clientName = call_.client;
		pending.emplace(ticket, std::move(call_), std::chrono::steady_clock::now() + approvalLimit);
		approval(
			std::move(clientName),
			[shared = shared, state = this, ticket](const bool allowed_) {
				postBack(shared, [state, ticket, allowed_] { state->answer(ticket, allowed_); });
			}
		);
	}

	void answer(const u64 ticket_, const bool allowed_) {
		if (not pending.has_value() || pending->ticket != ticket_) {
			return;
		}

		auto call = std::move(pending->call);
		pending.reset();

		if (not allowed_) {
			logCall(call, 1);
			fail(call.id, errorRefused, "the connect request was refused");
			return;
		}

		ref<const AgentSession> session = sessions.open(call.client, PermissionLevel::eRead);
		call.session = session.number;
		logCall(call, 0);
		send(Reply { call.id, ConnectResult { session.token.value() } });
	}

	void command(Call call_, ref<RunParams> params_) {
		call_.command = params_.argv.empty() ? String {} : cleanText(params_.argv.front());

		const auto* const session = sessions.find(params_.session);
		if (session == nullptr) {
			logCall(call_, 1);
			fail(call_.id, errorSession, "session unknown, run connect");
			return;
		}

		call_.session = session->number;
		call_.client = session->clientName;
		++outstanding;
		dispatch(
			[
				shared = shared,
				state = this,
				call = std::move(call_),
				argv = std::move(params_.argv),
				granted = session->granted
			] {
				if (isClosed(shared)) {
					return;
				}

				const auto tokens = Vector<StringView> { argv.begin(), argv.end() };
				/* boxed: too large for the inline storage of a posted task */
				auto done = make_uptr<Finished>(call, shared->registry.run(granted, tokens, call.client));
				postBack(shared, [state, done = std::move(done)] { state->finished(done->call, std::move(done->result)); });
			}
		);
	}

	void finished(ref<const Call> call_, RunResult result_) {
		logCall(call_, result_.exit);
		if (call_.connection == connection) {
			--outstanding;
			send(Reply { call_.id, std::move(result_) });
		}
	}

	void fail(const Opt<u64> id_, const s32 code_, const StringView message_) {
		send(Reply { id_, ErrorResult { code_, String { message_ } } });
	}

	void send(ref<const Reply> reply_) {
		auto frame = writeReply(reply_);
		if (not frame.has_value()) {
			frame = writeReply(Reply { reply_.id, RunResult { 1, {}, render(frame.error()) + '\n' } });
		}
		if (not frame.has_value()) {
			return;
		}

		idleSince = std::chrono::steady_clock::now();
		queued += *frame;
		/* a client that never reads its replies */
		if (queued.size() > 4 * maxFrameBytes) {
			drop();
			return;
		}

		flush();
	}

	void flush() {
		if (writing || queued.empty()) {
			return;
		}

		output = std::exchange(queued, {});
		writing = WriteFile(current, output.data(), static_cast<DWORD>(output.size()), nullptr, &out) ||
			GetLastError() == ERROR_IO_PENDING;
		if (not writing) {
			drop();
		}
	}

	void onOut() {
		auto bytes = DWORD {};
		writing = false;
		if (not GetOverlappedResult(current, &out, &bytes, FALSE)) {
			drop();
			return;
		}

		idleSince = std::chrono::steady_clock::now();
		flush();
	}

	void cancel() {
		auto bytes = DWORD {};
		CancelIoEx(current, nullptr);
		if (connecting || reading) {
			connecting = reading = false;
			GetOverlappedResult(current, &in, &bytes, TRUE);
		}
		if (std::exchange(writing, false)) {
			GetOverlappedResult(current, &out, &bytes, TRUE);
		}
	}

	/* ends the served connection and listens for the following one */
	void drop() {
		cancel();
		DisconnectNamedPipe(current);
		if (next != INVALID_HANDLE_VALUE) {
			CloseHandle(current);
			current = std::exchange(next, INVALID_HANDLE_VALUE);
		}

		/* nobody is left to receive a token */
		if (pending.has_value() && pending->call.connection == connection) {
			logCall(pending->call, 1);
			pending.reset();
		}

		++connection;
		outstanding = 0;
		skipping = false;
		input.clear();
		queued.clear();
		listen();
	}
};

PipeEndpoint::PipeEndpoint(
	std::filesystem::path projectRoot_,
	CommandRegistry registry_,
	ApprovalFunction approval_,
	DispatchFunction dispatch_,
	const std::chrono::milliseconds approvalLimit_,
	const std::chrono::milliseconds idleLimit_
) :
	_state(
		make_uptr<State>(
			std::move(projectRoot_),
			std::move(registry_),
			std::move(approval_),
			std::move(dispatch_),
			approvalLimit_,
			idleLimit_
		)
	) {}

PipeEndpoint::~PipeEndpoint() {
	stop();
}

Result<void, Diagnostic> PipeEndpoint::start() {

	if (_state->wake == nullptr || _state->in.hEvent == nullptr || _state->out.hEvent == nullptr) {
		return Result<void, Diagnostic>::unexpected(
			Diagnostic(Diagnostic::error(codes::agt("pipe-failed"), "the events of the pipe could not be created"))
		);
	}

	auto name = pipeName(_state->projectRoot);
	if (not name.has_value()) {
		return Result<void, Diagnostic>::unexpected(std::move(name.error()));
	}

	const auto sid = currentUserSid();
	if (not sid.has_value()) {
		return Result<void, Diagnostic>::unexpected(
			Diagnostic(Diagnostic::error(codes::agt("pipe-failed"), "the user of the editor cannot be read"))
		);
	}

	_state->name = std::move(*name);
	/* owner and only entry: this user; the client checks the owner */
	_state->security = std::format("O:{0}D:P(A;;GA;;;{0})", *sid);
	_state->current = _state->createInstance(FILE_FLAG_FIRST_PIPE_INSTANCE);
	if (_state->current == INVALID_HANDLE_VALUE) {
		const auto error = GetLastError();
		const auto taken = error == ERROR_ACCESS_DENIED || error == ERROR_PIPE_BUSY;
		return Result<void, Diagnostic>::unexpected(
			Diagnostic(
				Diagnostic::error(
					taken ? codes::agt("pipe-name-taken") : codes::agt("pipe-failed"),
					std::format("the pipe '{}' could not be created, error {}", _state->name, error)
				)
			)
		);
	}

	_state->thread.start([state = _state.get()](ref<async::AffineThread>) { state->run(); });
	return Result<void, Diagnostic> {};
}

void PipeEndpoint::stop() {
	withLock(_state->shared->mutex, [this] { _state->shared->closed = true; });
	_state->thread.stop();
}

/**/

namespace {
	template <typename Fn_>
	void postBack(ref<const smr<Shared>> shared_, Fn_&& fn_) {
		withLock(
			shared_->mutex,
			[&] {
				if (not shared_->closed) {
					shared_->thread->postDetached(std::forward<Fn_>(fn_));
				}
			}
		);
	}

	[[nodiscard]] bool isClosed(ref<const smr<Shared>> shared_) {
		return withLock(shared_->mutex, [&] { return shared_->closed; });
	}

	void logCall(ref<const Call> call_, const s32 exit_) {
		const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - call_.begun
		);
		::hg::Logger::info(
			"Agent call: client `{}`, session {}, request {}, command `{}`, exit {}, {} ms",
			call_.client,
			static_cast<u64>(call_.session),
			call_.id,
			call_.command,
			exit_,
			duration.count()
		);
	}
}

#else

struct PipeEndpoint::State {};

PipeEndpoint::PipeEndpoint(
	std::filesystem::path,
	CommandRegistry,
	ApprovalFunction,
	DispatchFunction,
	const std::chrono::milliseconds,
	const std::chrono::milliseconds
) :
	_state() {}

PipeEndpoint::~PipeEndpoint() = default;

Result<void, Diagnostic> PipeEndpoint::start() {
	return Result<void, Diagnostic>::unexpected(
		Diagnostic(Diagnostic::error(codes::agt("pipe-failed"), "named pipes need Windows"))
	);
}

void PipeEndpoint::stop() {}

#endif
