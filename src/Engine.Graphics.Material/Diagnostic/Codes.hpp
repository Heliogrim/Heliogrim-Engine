#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Diagnostics;
#endif

namespace hg::engine::graphics::material::codes {
	// numbers are frozen once published
	inline constexpr diag::DiagnosticCodeInfo table[] = {
		{ { { { "MAT" } }, 1 }, "overridable-static", "a static input cannot be overridable" },
		{ { { { "MAT" } }, 2 }, "static-texture", "a texture cannot be a static input" },
		{ { { { "MAT" } }, 3 }, "instance-bool", "a bool cannot be an instance input" },
		{ { { { "MAT" } }, 4 }, "duplicate-label", "two inputs have the same label" },
		{ { { { "MAT" } }, 5 }, "label-not-identifier", "a label is not an identifier" },
		{ { { { "MAT" } }, 6 }, "wrong-fallback", "a fallback does not fit the type of its input" }
	};

	consteval ref<const diag::DiagnosticCodeInfo> mat(const StringView key_) {
		return diag::findCode(table, key_);
	}
}
