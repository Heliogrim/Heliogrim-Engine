#pragma once

#include "../Declare/Declaration.hpp"
#include "../Declare/Shape.hpp"
#include "../Vocabulary/FeatureId.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	using FeatureSet = Vector<FeatureId>;

	/** The enabled feature closure a stage variant is specialised for. */
	struct Specialisation {
		FeatureSet features;
	};

	struct Edge {
		PassHandle from;
		PassHandle to;
		ResourceHandle resource;
	};

	/** Shape and enabled blocks declared into one `Declaration`, so handles are graph-wide. */
	struct ExpandedGraph {
		Vector<SlotId> slots;
		FeatureSet features;
		Declaration declaration;
		/* per pass, cleared by `prune` */
		Vector<bool> live;
	};

	/** The scope and every enclosing branch, innermost first. */
	[[nodiscard]] Vector<BranchRef> branchesOf(ref<const Declaration> declaration_, Opt<BranchRef> scope_);

	/** The branching whose different branches hold the two scopes, if any. */
	[[nodiscard]] Opt<u32> splitAt(ref<const Declaration> declaration_, ref<const Opt<BranchRef>> left_, ref<const Opt<BranchRef>> right_);

	/** The two passes sit in different branches of one switch, so at most one of them runs in a frame. */
	[[nodiscard]] bool exclusive(ref<const Declaration> declaration_, u32 left_, u32 right_);

	/** Whether `writer_`'s write of `handle_` reaches `reader_` on every path: each switch holding the writer but not the reader writes it in every branch. */
	[[nodiscard]] bool reachesEveryPath(ref<const Declaration> declaration_, u32 writer_, u32 reader_, ResourceHandle handle_);

	/** Ordering edges between passes: write to read, write to write, and read to the next write of a resource. */
	[[nodiscard]] Vector<Edge> edges(ref<const ExpandedGraph> graph_);
}
