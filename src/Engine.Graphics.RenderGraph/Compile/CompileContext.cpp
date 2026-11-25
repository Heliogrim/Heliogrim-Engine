#include "CompileContext.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

Vector<BranchRef> hg::engine::render::graph::branchesOf(ref<const Declaration> declaration_, Opt<BranchRef> scope_) {
	Vector<BranchRef> chain {};
	for (; scope_.has_value(); scope_ = declaration_.branchings[scope_->branching].scope) {
		chain.push_back(*scope_);
	}
	return chain;
}

Opt<u32> hg::engine::render::graph::splitAt(
	ref<const Declaration> declaration_,
	ref<const Opt<BranchRef>> left_,
	ref<const Opt<BranchRef>> right_
) {
	for (const auto& left : branchesOf(declaration_, left_)) {
		for (const auto& right : branchesOf(declaration_, right_)) {
			if (left.branching == right.branching && left.branch != right.branch) {
				return left.branching;
			}
		}
	}
	return None;
}

Vector<Edge> hg::engine::render::graph::edges(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto& passes = decl.passes;
	// Branches of one switch never run in the same frame, so nothing orders them.
	const auto exclusive = [&](const u32 left_, const u32 right_) {
		const auto split = splitAt(decl, passes[left_].scope, passes[right_].scope);
		return split.has_value() && not decl.branchings[*split].diverge;
	};
	const auto writerOf = [&](const Version version_) -> Opt<u32> {
		for (u32 idx = 0u; idx < passes.size(); ++idx) {
			if (std::ranges::contains(passes[idx].writes, version_, &DeclaredAccess::version)) {
				return idx;
			}
		}
		return None;
	};

	Vector<Edge> result {};
	for (u32 idx = 0u; idx < passes.size(); ++idx) {
		for (const auto& read : passes[idx].reads) {
			if (const auto writer = writerOf(read.version); writer.has_value() && *writer != idx && not exclusive(*writer, idx)) {
				result.push_back(Edge { { *writer }, { idx }, read.version.handle });
			}
		}

		for (const auto& write : passes[idx].writes) {
			// A prior version from a sibling branch never ran, so order after the newest one that did.
			for (u32 n = write.version.n; n-- > 0u;) {
				const Version prior { write.version.handle, n };
				for (u32 reader = 0u; reader < passes.size(); ++reader) {
					if (reader != idx && not exclusive(reader, idx) && std::ranges::contains(passes[reader].reads, prior, &DeclaredAccess::version)) {
						result.push_back(Edge { { reader }, { idx }, prior.handle });
					}
				}
				const auto writer = writerOf(prior);
				if (not writer.has_value() || *writer == idx || not exclusive(*writer, idx)) {
					if (writer.has_value() && *writer != idx) {
						result.push_back(Edge { { *writer }, { idx }, prior.handle });
					}
					break;
				}
			}
		}
	}
	return result;
}
