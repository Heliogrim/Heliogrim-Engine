#include "FeatureId.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

FeatureId hg::engine::render::graph::feature(const StringView name_) {
	// Process-wide table; node-based, so interned characters never move.
	static concurrent::SpinMutex mtx {};
	static auto& table = *new std::unordered_set<std::string> {};

	concurrent::SpinLock guard { mtx };
	const auto it = table.emplace(name_).first;
	return FeatureId { StringView { *it } };
}
