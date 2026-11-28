#include "Lifetimes.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

u64 ResourceHandleHash::operator()(ref<const ResourceHandle> handle_) const noexcept {
	return std::hash<u32> {}(handle_.index);
}

Lifetimes hg::engine::render::graph::lifetimes(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	auto result = Lifetimes {};
	for (u32 position = 0u; position < ordered_.size(); ++position) {
		const auto& pass = decl.passes[ordered_[position].index];
		for (const auto* accesses : { &pass.reads, &pass.writes }) {
			for (const auto& access : *accesses) {
				const auto handle = access.version.handle;
				if (decl.resources[handle.index].lifetime != Lifetime::eTransient) {
					continue;
				}

				result.try_emplace(handle, Interval { position, position }).first->second.last = position;
			}
		}
	}

	return result;
}
