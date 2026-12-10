#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::editor::codes {
	// numbers are frozen once published
	inline constexpr engine::diag::DiagnosticCodeInfo table[] = {
		{ { { { "EDT" } }, 1 }, "no-root-level", "the current universe has no root level" },
		{ { { { "EDT" } }, 2 }, "level-asset-unregistered", "no level asset is registered for the root level" },

		{ { { { "EDT" } }, 3 }, "layout-unreadable", "the shell layout file could not be read" },
		{ { { { "EDT" } }, 4 }, "layout-malformed", "the shell layout file is not valid" },
		{ { { { "EDT" } }, 5 }, "layout-version-unsupported", "the shell layout file has an unsupported older version" },
		{ { { { "EDT" } }, 6 }, "layout-newer-version", "the shell layout file was written by a newer editor" },
		{ { { { "EDT" } }, 7 }, "layout-write-failed", "the shell layout file could not be written" },

		{ { { { "EDT" } }, 8 }, "no-universe", "no universe is loaded" }
	};

	consteval ref<const engine::diag::DiagnosticCodeInfo> edt(const StringView key_) {
		return engine::diag::findCode(table, key_);
	}
}
