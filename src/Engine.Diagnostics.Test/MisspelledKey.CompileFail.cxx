// Built only by the `Engine.Diagnostics.MisspelledKeyFails` ctest: it must fail to compile.
//  `.cxx` keeps it out of the test executable's source glob.

import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::diag;
using namespace hg;

namespace {
	constexpr DiagnosticCodeInfo table[] {
		{ { { 'P', 'R', 'B', 0 }, 1 }, "registered-key", "registered" },
	};

	consteval ref<const DiagnosticCodeInfo> probe(const StringView key_) {
		return findCode(table, key_);
	}
}

u16 misspelledKeyNumber() {
	return probe("registred-key").code.number;
}
