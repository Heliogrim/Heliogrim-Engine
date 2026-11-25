#pragma once

#include "CompileContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/** Positions in the ordered pass list of the first and last access, both inclusive. */
	struct Interval {
		u32 first;
		u32 last;
	};

	struct ResourceHandleHash {
		[[nodiscard]] u64 operator()(const ResourceHandle& handle_) const noexcept;
	};

	using Lifetimes = DenseMap<ResourceHandle, Interval, ResourceHandleHash>;

	/** Transient resources only; persistent, history and imported resources get no interval. */
	[[nodiscard]] Lifetimes lifetimes(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_);
}
