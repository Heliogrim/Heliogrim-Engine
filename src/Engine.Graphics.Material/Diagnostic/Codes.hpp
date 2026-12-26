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
		{ { { { "MAT" } }, 6 }, "wrong-fallback", "a fallback does not fit the type of its input" },
		{ { { { "MAT" } }, 7 }, "static-set-name", "a static set name does not pick exactly one set" },
		{ { { { "MAT" } }, 8 }, "unknown-value-label", "a static set value names no input" },
		{ { { { "MAT" } }, 9 }, "instance-value", "a static set value names an instance input" },
		{ { { { "MAT" } }, 10 }, "wrong-value", "a static set value does not fit the type of its input" },
		{ { { { "MAT" } }, 11 }, "duplicate-value", "a static set names one input twice" },
		{ { { { "MAT" } }, 12 }, "missing-module", "the module of a material prototype is not found" },
		{ { { { "MAT" } }, 13 }, "binding-in-material", "a material module cannot declare a binding" },
		{ { { { "MAT" } }, 14 }, "foreign-toggle", "a material module cannot declare a toggle of its own" },
		{ { { { "MAT" } }, 15 }, "main-in-material", "a material module cannot declare `main`" },
		{ { { { "MAT" } }, 16 }, "wrong-surface", "a material module needs `fn surface(p: SurfaceInput) -> Surface`" },
		{ { { { "MAT" } }, 17 }, "reserved-name", "a material module cannot define a reserved function" },
		{ { { { "MAT" } }, 18 }, "coverage-reads-frame", "`coverage` cannot read `normal` or `tangent`" },
		{ { { { "MAT" } }, 19 }, "missing-body", "a material function has no body" },
		{ { { { "MAT" } }, 20 }, "spec-in-material", "a material module cannot declare `@spec` constants" }
	};

	consteval ref<const diag::DiagnosticCodeInfo> mat(const StringView key_) {
		return diag::findCode(table, key_);
	}
}
