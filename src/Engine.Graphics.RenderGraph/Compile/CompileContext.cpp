#include "CompileContext.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

Vector<BranchRef> hg::engine::render::graph::branchesOf(ref<const Declaration> declaration_, Opt<BranchRef> scope_) {
	auto chain = Vector<BranchRef> {};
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

bool hg::engine::render::graph::exclusive(ref<const Declaration> declaration_, const u32 left_, const u32 right_) {
	const auto split = splitAt(declaration_, declaration_.passes[left_].scope, declaration_.passes[right_].scope);
	return split.has_value() && not declaration_.branchings[*split].diverge;
}

bool hg::engine::render::graph::reachesEveryPath(
	ref<const Declaration> declaration_,
	const u32 writer_,
	const u32 reader_,
	const ResourceHandle handle_
) {
	const auto readerChain = branchesOf(declaration_, declaration_.passes[reader_].scope);
	for (const auto& outer : branchesOf(declaration_, declaration_.passes[writer_].scope)) {
		const auto& branching = declaration_.branchings[outer.branching];
		const auto shared = std::ranges::any_of(
			readerChain,
			[&](const auto& ref_) { return ref_.branching == outer.branching && ref_.branch == outer.branch; }
		);
		if (branching.diverge || shared) {
			continue;
		}

		for (u32 branch = 0u; branch < branching.branches; ++branch) {
			const auto covers = std::ranges::any_of(
				declaration_.passes,
				[&](const auto& pass_) {
					return std::ranges::any_of(
							branchesOf(declaration_, pass_.scope),
							[&](const auto& ref_) { return ref_.branching == outer.branching && ref_.branch == branch; }
						) &&
						std::ranges::contains(pass_.writes, handle_, [](const auto& write_) { return write_.view.handle; });
				}
			);
			if (not covers) {
				return false;
			}
		}
	}

	return true;
}

Vector<Edge> hg::engine::render::graph::edges(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	const auto& passes = decl.passes;
	const auto writerOf = [&](const Version version_) -> Opt<u32> {
		for (u32 idx = 0u; idx < passes.size(); ++idx) {
			if (std::ranges::contains(passes[idx].writes, version_, &DeclaredAccess::version)) {
				return idx;
			}
		}

		return None;
	};

	// The outermost switch holding the pass but not `other_`: its branches join before `other_`.
	const auto joinOf = [&](const u32 pass_, const u32 other_) -> Opt<u32> {
		auto result = Opt<u32> {};
		const auto outer = branchesOf(decl, passes[other_].scope);
		for (const auto& ref_ : branchesOf(decl, passes[pass_].scope)) {
			if (not decl.branchings[ref_.branching].diverge && not std::ranges::contains(outer, ref_.branching, &BranchRef::branching)) {
				result = ref_.branching;
			}
		}

		return result;
	};
	// The writers `idx_` sees at `version_` and below: the newest that ran and, across a switch it is outside of, every branch's
	// last writer plus the pre-switch one. `lowest` is the oldest version walked.
	struct Joined {
		Vector<u32> writers;
		u32 lowest;
	};

	const auto joined = [&](const Version version_, const u32 idx_) {
		auto result = Joined { {}, version_.n };
		auto join = Opt<u32> {};
		for (u32 n = version_.n + 1u; n-- > 0u;) {
			result.lowest = n;
			const auto writer = writerOf(Version { version_.handle, n });
			if (not writer.has_value()) {
				break;
			}

			if (*writer == idx_ || exclusive(decl, *writer, idx_)) {
				continue;
			}

			result.writers.push_back(*writer);
			if (join.has_value()) {
				if (not std::ranges::contains(branchesOf(decl, passes[*writer].scope), *join, &BranchRef::branching)) {
					break;
				}

				continue;
			}

			join = joinOf(*writer, idx_);
			if (not join.has_value()) {
				break;
			}
		}

		return result;
	};

	auto result = Vector<Edge> {};
	for (u32 idx = 0u; idx < passes.size(); ++idx) {
		for (const auto& read : passes[idx].reads) {
			if (read.version.n == 0u) {
				continue;
			}

			for (const auto writer : joined(read.version, idx).writers) {
				result.push_back(Edge { { writer }, { idx }, read.version.handle });
			}
		}

		for (const auto& write : passes[idx].writes) {
			if (write.version.n == 0u) {
				continue;
			}

			// A prior version from a sibling branch never ran, so order after the newest one that did.
			const auto prior = joined(Version { write.version.handle, write.version.n - 1u }, idx);
			for (u32 n = prior.lowest; n < write.version.n; ++n) {
				const auto version = Version { write.version.handle, n };
				for (u32 reader = 0u; reader < passes.size(); ++reader) {
					if (reader != idx && not exclusive(decl, reader, idx) && std::ranges::contains(
						passes[reader].reads,
						version,
						&DeclaredAccess::version
					)) {
						result.push_back(Edge { { reader }, { idx }, version.handle });
					}
				}
			}

			for (const auto writer : prior.writers) {
				result.push_back(Edge { { writer }, { idx }, write.version.handle });
			}
		}
	}

	return result;
}
