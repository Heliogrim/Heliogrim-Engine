#pragma once

#include "Reply.hpp"
#include "Request.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	/** Of one message including its line end. */
	inline constexpr auto maxFrameBytes = 1uLL << 20;

	/** How long a `connect` request waits for the user. */
	inline constexpr auto connectApprovalLimit = std::chrono::milliseconds { 120'000 };

	inline constexpr auto protocolVersion = 1;

	[[nodiscard]] extern Result<Request, engine::diag::Diagnostic> parseRequest(const StringView line_);

	[[nodiscard]] extern Result<Reply, engine::diag::Diagnostic> parseReply(const StringView line_);

	/** The line ends with `\n`. Fails if it would exceed maxFrameBytes. */
	[[nodiscard]] extern Result<String, engine::diag::Diagnostic> writeRequest(ref<const Request> request_);

	[[nodiscard]] extern Result<String, engine::diag::Diagnostic> writeReply(ref<const Reply> reply_);
}
