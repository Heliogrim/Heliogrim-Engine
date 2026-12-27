#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	using ShaderReader = std::function<Opt<String>(StringView)>;

	/** The non-owning view of a `ShaderReader` for callees that only call it. */
	using ShaderReaderRef = FnRef<Opt<String>(StringView)>;
}
