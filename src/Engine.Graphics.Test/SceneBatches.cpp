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

namespace {
	/** Every view of every unit is in one batch of its group, the views of a unit side by side. */
	void expectValid(ref<const Vector<ViewBatch>> batches_, ref<const Vector<BatchUnit>> units_);
}

namespace hg::test {
	TEST(SceneBatches, NoUnitsGiveNoBatches) {
		EXPECT_TRUE(batchViews({}, {}, NodeList {}).empty());
	}

	TEST(SceneBatches, GroupThatFitsKeepsTheGivenOrder) {
		const auto views = Vector<ViewRecord>(32uz, viewAt(0.F));
		auto units = singles(32u);
		std::ranges::reverse(units);

		const auto batches = batchViews(views, units, NodeList {});
		ASSERT_EQ(batches.size(), 1uz);
		ASSERT_EQ(batches[0].views.size(), 32uz);
		for (auto i = 0u; i < 32u; ++i) {
			EXPECT_EQ(batches[0].views[i], 31u - i);
		}
	}

	TEST(SceneBatches, CubesAndCascadesAreNeverSplit) {
		const auto views = Vector<ViewRecord>(50uz, viewAt(0.F));
		auto units = Vector<BatchUnit> {};
		auto first = 0u;
		for (const auto count : { 6u, 4u, 1u, 6u, 6u, 4u, 6u, 4u, 6u, 6u, 1u }) {
			units.emplace_back(0u, first, count);
			first += count;
		}

		const auto batches = batchViews(views, units, NodeList {});
		EXPECT_EQ(batches.size(), 2uz);
		expectValid(batches, units);
	}

	TEST(SceneBatches, FortyViewsGiveTwoBatches) {
		const auto views = Vector<ViewRecord>(40uz, viewAt(0.F));
		const auto units = singles(40u);

		const auto batches = batchViews(views, units, NodeList {});
		EXPECT_EQ(batches.size(), 2uz);
		expectValid(batches, units);
	}

	TEST(SceneBatches, ViewGroupsNeverMix) {
		const auto views = Vector<ViewRecord>(80uz, viewAt(0.F));
		auto units = singles(80u);
		for (auto i = 0u; i < 80u; ++i) {
			units[i].viewGroup = i % 2u == 0u ? 7u : 3u;
		}

		const auto batches = batchViews(views, units, NodeList {});
		ASSERT_EQ(batches.size(), 4uz);
		expectValid(batches, units);
	}

	TEST(SceneBatches, InstanceLimitSplitsAndLeavesALargeUnitAlone) {
		const auto views = Vector<ViewRecord>(5uz, viewAt(0.F));
		auto nodes = NodeList {};
		nodes.statics.push_back(blockAt(0.F, 10u));
		const auto units = Vector<BatchUnit> {
			BatchUnit { .firstView = 0u },
			BatchUnit { .firstView = 1u, .viewCount = 3u },
			BatchUnit { .firstView = 4u }
		};

		const auto batches = batchViews(views, units, nodes, 25u);
		ASSERT_EQ(batches.size(), 2uz);
		expectValid(batches, units);
		EXPECT_EQ(batches[0].views, (Vector<u32> { 0u, 4u }));
		EXPECT_EQ(batches[1].views, (Vector<u32> { 1u, 2u, 3u }));
		EXPECT_EQ(batchViews(views, units, nodes, 49u).size(), 2uz);
		EXPECT_EQ(batchViews(views, units, nodes, 50u).size(), 1uz);
	}
}

/**/

namespace {
	void expectValid(ref<const Vector<ViewBatch>> batches_, ref<const Vector<BatchUnit>> units_) {
		auto expected = 0uz;
		auto actual = 0uz;
		for (const auto& batch : batches_) {
			EXPECT_LE(batch.views.size(), maxBatchViews);
			actual += batch.views.size();
		}

		for (const auto& unit : units_) {
			expected += unit.viewCount;
			auto found = 0u;
			for (const auto& batch : batches_) {
				const auto at = std::ranges::find(batch.views, unit.firstView);
				if (at == batch.views.end()) {
					continue;
				}

				++found;
				EXPECT_EQ(batch.viewGroup, unit.viewGroup);
				ASSERT_GE(batch.views.end() - at, unit.viewCount);
				for (auto i = 0u; i < unit.viewCount; ++i) {
					EXPECT_EQ(at[i], unit.firstView + i);
				}
			}

			EXPECT_EQ(found, 1u) << "unit at view " << unit.firstView;
		}

		EXPECT_EQ(actual, expected);
	}
}
