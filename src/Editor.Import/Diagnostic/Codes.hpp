#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Diagnostics;
#endif

namespace hg::editor::import::codes {
	// numbers are frozen once published
	inline constexpr engine::diag::DiagnosticCodeInfo table[] = {
		{ { { { "IMP" } }, 1 }, "format-unsupported", "no translator is registered for the source's format" },
		{ { { { "IMP" } }, 2 }, "source-unreadable", "the source file could not be read or parsed" },
		{ { { { "IMP" } }, 3 }, "part-invalid", "a part of the source is malformed and was skipped" },
		{ { { { "IMP" } }, 4 }, "guid-collision", "a part guid collides with an existing asset" },
		{ { { { "IMP" } }, 5 }, "commit-failed", "the import commit failed; the old content is intact" },
		{ { { { "IMP" } }, 6 }, "input-unmapped", "a source input has no mapping in the engine" },
		{ { { { "IMP" } }, 7 }, "compression-refused", "the source uses a compression the importer refuses" },
		{ { { { "IMP" } }, 8 }, "uri-outside-source", "a referenced uri points outside the source's tree" },
		{ { { { "IMP" } }, 9 }, "weights-renormalised", "skin weights did not sum to one and were renormalised" },
		{ { { { "IMP" } }, 10 }, "source-missing", "a source or dependency file is missing" },
		{ { { { "IMP" } }, 11 }, "polygons-triangulated", "polygons with more than three corners were split into triangles" },
		{ { { { "IMP" } }, 12 }, "tangents-skipped", "a primitive lacks normals or uv0, or its tangent solve failed, and keeps no tangents" },
		{ { { { "IMP" } }, 13 }, "record-unreadable", "an import record could not be read" },
		{ { { { "IMP" } }, 14 }, "record-read-only", "an import record that loaded read-only cannot be saved" },
		{ { { { "IMP" } }, 15 }, "material-missing",
				"a mesh primitive names no material; it gets the default material unless one is assigned" },
		{ { { { "IMP" } }, 16 }, "record-path-unknown", "a fix names a record path the import record does not have" }
	};

	consteval ref<const engine::diag::DiagnosticCodeInfo> imp(const StringView key_) {
		return engine::diag::findCode(table, key_);
	}
}
