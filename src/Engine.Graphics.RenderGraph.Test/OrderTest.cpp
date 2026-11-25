#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg::engine::render::graph;
using namespace hg;

namespace RenderGraph {
	namespace {
		using Use = std::pair<u32, AccessFlags>;

		/** Adds a pass; resource `r` written at version 1 by one pass, and read at that version. */
		u32 addPass(
			ref<ExpandedGraph> graph_,
			Vector<Use> reads_,
			Vector<Use> writes_,
			Vector<DeclaredPlacement> placements_ = {}
		) {
			auto pass = DeclaredPass {};
			pass.name = "p";
			pass.placements = std::move(placements_);
			const auto writers = [&](const u32 res_) {
				return static_cast<u32>(std::ranges::count_if(
					graph_.declaration.passes,
					[&](const auto& earlier_) {
						return std::ranges::any_of(earlier_.writes, [&](const auto& w_) { return w_.version.handle.index == res_; });
					}
				));
			};
			// a read sees the latest version declared so far; a not yet written resource reads version 1
			for (const auto& [res, access] : reads_) {
				pass.reads.push_back(DeclaredAccess { whole({ res }), Version { { res }, std::max(1u, writers(res)) }, access, {} });
			}

			for (const auto& [res, access] : writes_) {
				// the n-th pass writing a resource produces its version n
				const auto version = writers(res) + 1u;
				pass.writes.push_back(DeclaredAccess { whole({ res }), Version { { res }, version }, access, {} });
			}

			graph_.declaration.passes.push_back(std::move(pass));
			graph_.live.push_back(true);
			return static_cast<u32>(graph_.declaration.passes.size() - 1uz);
		}

		u32 positionOf(ref<const Vector<PassHandle>> order_, u32 pass_) {
			return static_cast<u32>(std::ranges::find(order_, PassHandle { pass_ }) - order_.begin());
		}

		void expectRespectsEdges(ref<const ExpandedGraph> graph_, ref<const Vector<PassHandle>> order_) {
			ASSERT_EQ(order_.size(), graph_.declaration.passes.size());
			for (const auto& edge : edges(graph_)) {
				ASSERT_LT(positionOf(order_, edge.from.index), positionOf(order_, edge.to.index));
			}
		}

		ExpandedGraph slotted() {
			auto graph = ExpandedGraph {};
			graph.slots = { slot("early"), slot("late") };
			// P0 reads what P1 writes, declared out of dependency order; P2 and P3 are independent.
			addPass(graph, { { 1u, Access::eSampled } }, { { 0u, Access::eColorWrite } });
			addPass(graph, {}, { { 1u, Access::eColorWrite } });
			addPass(graph, {}, { { 2u, Access::eColorWrite } }, { { slot("late"), Placement::eIn, {} } });
			addPass(graph, {}, { { 3u, Access::eColorWrite } }, { { slot("early"), Placement::eIn, {} } });
			return graph;
		}
	}

	TEST(Order, OrderIsTopological) {
		const auto graph = slotted();
		const auto result = order(graph);

		expectRespectsEdges(graph, result);
		// slot order: "early" before "late"; P0 waits on P1, so P1 then P0 follow
		ASSERT_EQ(result.size(), 4uz);
		ASSERT_EQ(result[0].index, 3u);
		ASSERT_EQ(result[1].index, 2u);
		ASSERT_EQ(result[2].index, 1u);
		ASSERT_EQ(result[3].index, 0u);
	}

	TEST(Order, OrderIsDeterministicAcrossRuns) {
		const auto first = order(slotted());
		for (auto run = 0; run < 100; ++run) {
			ASSERT_EQ(order(slotted()), first);
		}
	}

	TEST(Order, ReorderNeverCrossesEdge) {
		for (const auto seed : { 1u, 2u, 3u, 7u, 42u, 99u, 1234u, 31337u }) {
			auto rng = std::mt19937 { seed };

			// node i writes resource i; declaration slot of node i is perm[i], so declaration order is not topological
			Vector<u32> perm(20uz);
			std::ranges::iota(perm, 0u);
			std::ranges::shuffle(perm, rng);
			Vector<Vector<Use>> reads(20uz);
			for (u32 node = 1u; node < 20u; ++node) {
				for (u32 dep = 0u; dep < node; ++dep) {
					if (rng() % 4u == 0u) {
						reads[node].push_back({ dep, rng() % 2u ? Access::eSampled : Access::eStorageRead });
					}
				}
			}

			Vector<u32> byDeclaration(20uz);
			for (u32 node = 0u; node < 20u; ++node) {
				byDeclaration[perm[node]] = node;
			}

			auto graph = ExpandedGraph {};
			for (const auto node : byDeclaration) {
				addPass(graph, reads[node], { { node, rng() % 2u ? Access::eColorWrite : Access::eStorageWrite } });
			}

			auto result = order(graph);
			expectRespectsEdges(graph, result);
			auto sorted = result;
			const auto inputCost = cost(graph, result);
			optimise(result, graph);
			ASSERT_LE(cost(graph, result), inputCost);
			expectRespectsEdges(graph, result);
			std::ranges::sort(sorted, {}, &PassHandle::index);
			std::ranges::sort(result, {}, &PassHandle::index);
			ASSERT_EQ(result, sorted);
		}
	}

	TEST(Order, ReorderCutsLayoutChanges) {
		// A writes X, B and D read it as storage, C samples it: declaration order flips layout three times.
		auto graph = ExpandedGraph {};
		addPass(graph, {}, { { 0u, Access::eColorWrite } });
		addPass(graph, { { 0u, Access::eStorageRead } }, {});
		addPass(graph, { { 0u, Access::eSampled } }, {});
		addPass(graph, { { 0u, Access::eStorageRead } }, {});

		auto result = order(graph);
		const auto before = layoutChanges(graph, result);
		optimise(result, graph);

		expectRespectsEdges(graph, result);
		ASSERT_LT(layoutChanges(graph, result), before);
	}

	TEST(Order, ReorderGroupsSameAttachmentWriters) {
		// A and C write X (C after A), B writes Y: declaration order switches attachments twice.
		auto graph = ExpandedGraph {};
		addPass(graph, {}, { { 0u, Access::eColorWrite } });
		addPass(graph, {}, { { 1u, Access::eColorWrite } });
		addPass(graph, {}, { { 0u, Access::eColorWrite } });

		auto result = order(graph);
		ASSERT_EQ(cost(graph, result), 2u);
		optimise(result, graph);

		expectRespectsEdges(graph, result);
		ASSERT_EQ(cost(graph, result), 1u);
		ASSERT_EQ(result[0].index, 0u);
		ASSERT_EQ(result[1].index, 2u);
		ASSERT_EQ(result[2].index, 1u);
	}

	TEST(Order, EqualCostTiesFollowSlotRank) {
		// independent passes; the one in the earlier slot comes first although declared second
		auto graph = ExpandedGraph {};
		graph.slots = { slot("early"), slot("late") };
		addPass(graph, {}, { { 0u, Access::eColorWrite } }, { { slot("late"), Placement::eIn, {} } });
		addPass(graph, {}, { { 1u, Access::eColorWrite } }, { { slot("early"), Placement::eIn, {} } });

		auto result = Vector<PassHandle> { { 0u }, { 1u } };
		optimise(result, graph);

		ASSERT_EQ(result[0].index, 1u);
		ASSERT_EQ(result[1].index, 0u);
	}

	TEST(Order, OptimiseNeverIncreasesCost) {
		const AccessFlags writes[] = { Access::eColorWrite, Access::eStorageWrite, Access::eDepthWrite };
		const AccessFlags reads[] = { Access::eSampled, Access::eStorageRead, Access::eDepthRead };
		for (u32 seed = 1u; seed <= 400u; ++seed) {
			auto rng = std::mt19937 { seed };
			auto graph = ExpandedGraph {};
			// reads only target resources an earlier pass wrote, so every edge points forward and the graph stays acyclic
			auto written = Vector<u32> {};
			for (auto pass = 0; pass < 9; ++pass) {
				auto in = Vector<Use> {};
				for (auto n = rng() % 3u; n > 0u && not written.empty(); --n) {
					in.push_back({ written[rng() % written.size()], reads[rng() % 3u] });
				}

				const auto target = rng() % 3u;
				addPass(graph, in, { { target, writes[rng() % 3u] } });
				written.push_back(target);
			}

			auto result = order(graph);
			const auto input = result;
			optimise(result, graph);

			expectRespectsEdges(graph, result);
			ASSERT_LE(cost(graph, result), cost(graph, input)) << "seed " << seed;
		}
	}

	TEST(Order, CycleKeepsEveryPass) {
		// P0 and P1 each read what the other writes
		auto graph = ExpandedGraph {};
		addPass(graph, { { 1u, Access::eSampled } }, { { 0u, Access::eColorWrite } });
		addPass(graph, { { 0u, Access::eSampled } }, { { 1u, Access::eColorWrite } });

		const auto result = order(graph);

		ASSERT_EQ(result.size(), 2uz);
		ASSERT_EQ(result[0].index, 0u);
		ASSERT_EQ(result[1].index, 1u);
	}

	TEST(Order, CycleReleasesEarliestPendingPass) {
		// P1 and P2 form a cycle and P0 waits on P2: nothing is ready, so the lowest-index pending pass (P0) is released first.
		auto graph = ExpandedGraph {};
		addPass(graph, { { 2u, Access::eSampled } }, { { 0u, Access::eColorWrite } });
		addPass(graph, { { 2u, Access::eSampled } }, { { 1u, Access::eColorWrite } });
		addPass(graph, { { 1u, Access::eSampled } }, { { 2u, Access::eColorWrite } });

		const auto result = order(graph);

		ASSERT_EQ(result.size(), 3uz);
		ASSERT_EQ(result[0].index, 0u);
		auto sorted = result;
		std::ranges::sort(sorted, {}, &PassHandle::index);
		ASSERT_EQ(sorted, (Vector<PassHandle> { { 0u }, { 1u }, { 2u } }));
	}

	TEST(Order, OptimiseKeepsOrderOnCycle) {
		auto graph = ExpandedGraph {};
		addPass(graph, { { 1u, Access::eSampled } }, { { 0u, Access::eColorWrite } });
		addPass(graph, { { 0u, Access::eSampled } }, { { 1u, Access::eColorWrite } });

		auto result = order(graph);
		const auto input = result;
		optimise(result, graph);

		ASSERT_EQ(result, input);
	}
}
