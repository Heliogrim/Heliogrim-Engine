#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::editor::agent::codes {
	// numbers are frozen once published
	inline constexpr engine::diag::DiagnosticCodeInfo table[] = {
		{ { { { "AGT" } }, 1 }, "project-path", "the project path cannot name a pipe" },
		{ { { { "AGT" } }, 2 }, "malformed-frame", "the frame is no valid message" },
		{ { { { "AGT" } }, 3 }, "frame-too-large", "the frame exceeds the size limit" },
		{ { { { "AGT" } }, 4 }, "missing-field", "the message lacks a field" },
		{ { { { "AGT" } }, 5 }, "wrong-type", "a field of the message has the wrong type" },
		{ { { { "AGT" } }, 6 }, "unknown-method", "no method of this name" },
		{ { { { "AGT" } }, 7 }, "level-refused", "the session may not run this command" },
		{ { { { "AGT" } }, 8 }, "not-run", "the editor did not run the command" },
		{ { { { "AGT" } }, 9 }, "pipe-failed", "the pipe could not be created" },
		{ { { { "AGT" } }, 10 }, "pipe-name-taken", "another endpoint holds the pipe name of this project" },
		{ { { { "AGT" } }, 11 }, "nothing-sent", "nothing was sent to the editor" },
		{ { { { "AGT" } }, 12 }, "outcome-unknown", "no reply came, the outcome is unknown" },
		{ { { { "AGT" } }, 13 }, "refused", "the editor refused the request" }
	};

	consteval ref<const engine::diag::DiagnosticCodeInfo> agt(const StringView key_) {
		return engine::diag::findCode(table, key_);
	}
}
