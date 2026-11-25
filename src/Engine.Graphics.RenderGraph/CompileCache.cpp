#include "CompileCache.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

CompileCache::CompileCache() = default;

CompileCache::~CompileCache() = default;

Arci<const CompiledGraph> CompileCache::find(ref<const GraphKey> key_) const {
	concurrent::SpinLock guard { _mtx };
	const auto found = _entries.find(key_);
	return found != _entries.end() ? found->second : Arci<const CompiledGraph> {};
}

Arci<const CompiledGraph> CompileCache::insert(const Arci<const CompiledGraph> graph_) {
	const auto key = graph_->key();
	concurrent::SpinLock guard { _mtx };
	return _entries.try_emplace(key, std::move(graph_)).first->second;
}
