
#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Diagnostics;
#endif
#pragma once


namespace hg::engine::storage::package::codes {
	// numbers are frozen once published
	inline constexpr diag::DiagnosticCodeInfo table[] = {
		{ { { { "STO" } }, 1 }, "package-malformed", "package header, sizes, index or guids fail the open checks" },
		{ { { { "STO" } }, 2 }, "package-checksum", "package CRC32 differs from the stored one" },
		{ { { { "STO" } }, 3 }, "package-newer", "package header version is above the reader's" },
		{ { { { "STO" } }, 4 }, "package-commit-failed", "package commit (temp write, flush or rename) failed; the old package is intact" },
		{ { { { "STO" } }, 5 }, "archive-type-unknown", "index entry with an archive type this build does not know; the archive is unavailable" },
		{ { { { "STO" } }, 6 }, "package-slot-fallback",
				"newest package slot has a bad index; the package opened on the older generation" },
		{ { { { "STO" } }, 7 }, "storage-access-denied", "a storage resource is locked or not accessible" },
		{ { { { "STO" } }, 8 }, "storage-io-failed", "a storage read, write or commit failed" },
		{ { { { "STO" } }, 9 }, "storage-request-invalid", "a storage request named an invalid url, range or storage type" },
		{ { { { "STO" } }, 10 }, "storage-out-of-memory", "a storage operation ran out of memory" }
	};

	consteval ref<const diag::DiagnosticCodeInfo> sto(const StringView key_) {
		return diag::findCode(table, key_);
	}
}
