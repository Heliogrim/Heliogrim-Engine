#pragma once

#include "CompiledGraph.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Compiled graphs by key, in memory only. Thread-safe: fibers may `insert` while frames `find`. `find` hands out an owning
	 * ref, and an entry is never replaced, so a graph stays alive for as long as any frame holds it.
	 */
	class CompileCache {
	public:
		using this_type = CompileCache;

	public:
		CompileCache();

		~CompileCache();

	private:
		// shortcut: entries are never evicted, add eviction when shapes and settings multiply.
		mutable concurrent::SpinMutex _mtx;
		DenseMap<GraphKey, Arci<const CompiledGraph>, GraphKeyHash> _entries;

	public:
		/** Empty on a miss. */
		[[nodiscard]] Arci<const CompiledGraph> find(ref<const GraphKey> key_) const;

		/** Keeps an existing entry under the same key; returns the entry now cached. */
		Arci<const CompiledGraph> insert(Arci<const CompiledGraph> graph_);
	};
}
