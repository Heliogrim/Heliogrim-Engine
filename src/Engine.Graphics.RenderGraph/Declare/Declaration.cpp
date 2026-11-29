#include "Declaration.hpp"

import Engine.Diagnostics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

engine::diag::Location hg::engine::render::graph::locate(ref<const std::source_location> where_) {
	return diag::SourceSpan {
		.file = String { where_.file_name() },
		.begin = 0u,
		.end = 0u,
		.line = static_cast<u32>(where_.line()),
		.column = static_cast<u32>(where_.column())
	};
}

SlotId hg::engine::render::graph::slot(const StringView name_) {
	// Shares the feature intern table; both only need stable characters.
	return SlotId { feature(name_).name };
}
