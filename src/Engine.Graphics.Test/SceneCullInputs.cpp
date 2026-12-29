#include "pch.h"

/**/

#include "SceneViewFixtures.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using hg::test::blockAt;
using hg::test::viewAt;

namespace {
	/** Every second view looks at the cluster of 10 instances, the others at the one of 20. */
	[[nodiscard]] Vector<ViewRecord> fortyViews();

	[[nodiscard]] NodeList cullNodeList();
}

namespace hg::test {
	TEST(SceneCullInputs, NoViewsGiveNoBatches) {
		const auto inputs = makeCullInputs({}, {}, NodeList {});
		EXPECT_TRUE(inputs.batches.empty());
		EXPECT_TRUE(inputs.views.empty());
		EXPECT_TRUE(inputs.ranges.empty());
		EXPECT_EQ(inputs.visibleCapacity, 0u);
	}

	TEST(SceneCullInputs, ViewsAreStoredBatchByBatch) {
		const auto views = fortyViews();
		const auto units = singles(40u);
		const auto nodes = cullNodeList();

		const auto inputs = makeCullInputs(views, units, nodes);
		const auto batches = batchViews(views, units, nodes);
		ASSERT_EQ(batches.size(), 2uz);
		ASSERT_EQ(inputs.batches.size(), 2uz);
		ASSERT_EQ(inputs.views.size(), 40uz);
		ASSERT_EQ(inputs.viewOf.size(), 40uz);

		auto next = 0u;
		for (auto b = 0uz; b < batches.size(); ++b) {
			EXPECT_EQ(inputs.batches[b].viewGroup, batches[b].viewGroup);
			EXPECT_EQ(inputs.batches[b].firstView, next);
			ASSERT_EQ(inputs.batches[b].viewCount, batches[b].views.size());
			for (const auto view : batches[b].views) {
				EXPECT_EQ(inputs.viewOf[next], view);
				EXPECT_TRUE(std::ranges::equal(
					std::as_bytes(std::span { &inputs.views[next], 1uz }),
					std::as_bytes(std::span { &views[view], 1uz })
				));
				++next;
			}
		}

		EXPECT_EQ(next, 40u);
	}

	TEST(SceneCullInputs, RangesPartitionTheVisibleListOfEachBatch) {
		const auto views = fortyViews();
		const auto nodes = cullNodeList();
		const auto limits = instanceLimits(views, nodes);

		const auto inputs = makeCullInputs(views, singles(40u), nodes);
		ASSERT_EQ(inputs.ranges.size(), 40uz);

		auto largest = 0u;
		for (const auto& batch : inputs.batches) {
			auto next = 0u;
			for (auto i = batch.firstView; i < batch.firstView + batch.viewCount; ++i) {
				EXPECT_EQ(inputs.ranges[i].first, next);
				EXPECT_EQ(inputs.ranges[i].capacity, limits[inputs.viewOf[i]]);
				next += inputs.ranges[i].capacity;
			}

			largest = std::max(largest, next);
		}

		EXPECT_GT(largest, 0u);
		EXPECT_EQ(inputs.visibleCapacity, largest);
	}

	TEST(SceneCullInputs, RootsHoldEveryBlockAndEscapedNodeOnce) {
		const auto nodes = cullNodeList();

		const auto inputs = makeCullInputs(fortyViews(), singles(40u), nodes);

		EXPECT_EQ(inputs.roots, (Vector<u32> { 3u, 7u, 9u, escapedNodeBit | 0u, escapedNodeBit | 1u }));
		ASSERT_EQ(inputs.escaped.size(), 2uz);
		EXPECT_EQ(inputs.escaped[1].first, 5u);
	}
}

/**/

namespace {
	Vector<ViewRecord> fortyViews() {
		auto out = Vector<ViewRecord> {};
		for (auto i = 0u; i < 40u; ++i) {
			out.push_back(viewAt((i % 2u == 0u ? 0.F : 10'000.F) + static_cast<f32>(i) * 0.01F));
		}

		return out;
	}

	NodeList cullNodeList() {
		auto out = NodeList {};
		for (const auto& [x, count] : { std::pair { 0.F, 10u }, std::pair { 10'000.F, 20u } }) {
			out.statics.emplace_back(blockAt(x, count));
		}

		out.blocks = { 3u, 7u, 9u };
		out.escaped.resize(2uz);
		out.escaped[1].first = 5u;
		return out;
	}
}
