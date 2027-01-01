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
		EXPECT_EQ(inputs.pairCapacity, 0u);
		EXPECT_EQ(inputs.slotCountCapacity, 0u);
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

	TEST(SceneCullInputs, RangesPartitionThePairsOfEachBatch) {
		const auto views = fortyViews();
		const auto nodes = cullNodeList();
		const auto limits = drawLimits(views, nodes);

		const auto inputs = makeCullInputs(views, singles(40u), nodes);
		ASSERT_EQ(inputs.ranges.size(), 40uz);

		auto largest = 0u;
		for (const auto& batch : inputs.batches) {
			auto next = 0u;
			for (auto i = batch.firstView; i < batch.firstView + batch.viewCount; ++i) {
				EXPECT_EQ(inputs.ranges[i].first, next);
				EXPECT_EQ(inputs.ranges[i].capacity, limits[inputs.viewOf[i]].pairs);
				EXPECT_EQ(inputs.ranges[i].itemCapacity, limits[inputs.viewOf[i]].items);
				next += inputs.ranges[i].capacity;
			}

			largest = std::max(largest, next);
		}

		EXPECT_GT(largest, 0u);
		EXPECT_EQ(inputs.pairCapacity, largest);
	}

	TEST(SceneCullInputs, ViewsCountOnlyTheSlotsOfTheirKind) {
		auto views = Vector<ViewRecord> { viewAt(0.F), viewAt(0.F), viewAt(0.F) };
		views[1].flags = static_cast<u32>(ViewKind::eShadow) | static_cast<u32>(ViewFlag::eSinglePhase);

		auto nodes = cullNodeList();
		nodes.slots = SlotLayout {
			.ranges = {
				SlotRange { .bin = 0u, .first = 0u, .used = 1u, .capacity = 4u },
				SlotRange { .bin = 2u, .first = 4u, .used = 2u, .capacity = 6u },
				SlotRange { .bin = shadowSlotBit, .first = 10u, .used = 1u, .capacity = 3u }
			},
			.indexCapacity = 16u,
			.binCount = 5u
		};

		const auto inputs = makeCullInputs(views, singles(3u), nodes);
		ASSERT_EQ(inputs.ranges.size(), 3uz);

		auto next = 0u;
		for (const auto& [range, view] : std::views::zip(inputs.ranges, inputs.viewOf)) {
			EXPECT_EQ(range.slotFirst, view == 1u ? 10u : 0u);
			EXPECT_EQ(range.slotCount, view == 1u ? 3u : 10u);
			EXPECT_EQ(range.countFirst, next);
			EXPECT_EQ(range.indexCapacity, 16u);
			EXPECT_EQ(range.binCount, 5u);
			next += range.slotCount;
		}

		EXPECT_EQ(next, 23u);
		EXPECT_EQ(inputs.slotCountCapacity, next);
	}

	TEST(SceneCullInputs, BinsGetADrawCountForEveryLimit) {
		auto views = Vector<ViewRecord> { viewAt(0.F), viewAt(0.F), viewAt(0.F) };
		views[1].flags = static_cast<u32>(ViewKind::eShadow);

		auto nodes = cullNodeList();
		nodes.slots.ranges = {
			SlotRange { .bin = 0u, .first = 0u, .used = 1u, .capacity = 4u },
			SlotRange { .bin = 2u, .first = 4u, .used = 2u, .capacity = 1021u },
			SlotRange { .bin = shadowSlotBit | 1u, .first = 1025u, .used = 1u, .capacity = 3u }
		};

		const auto inputs = makeCullInputs(views, singles(3u), nodes, std::numeric_limits<u64>::max(), 4u);
		ASSERT_EQ(inputs.drawBins.size(), 3uz);
		EXPECT_EQ(inputs.drawBins[1].first, 4u);
		EXPECT_EQ(inputs.drawBins[1].capacity, 1021u);
		EXPECT_EQ(inputs.drawBins[1].countFirst, 1u);
		// 1 for the first bin and 256 for the second
		EXPECT_EQ(inputs.drawBins[2].countFirst, 257u);
		EXPECT_EQ(inputs.drawBins[2].bin, shadowSlotBit | 1u);

		auto groups = 0u;
		auto counts = 0u;
		for (const auto& [range, view] : std::views::zip(inputs.ranges, inputs.viewOf)) {
			const auto shadow = view == 1u;
			EXPECT_EQ(range.drawBinFirst, shadow ? 2u : 0u);
			EXPECT_EQ(range.drawBinCount, shadow ? 1u : 2u);
			EXPECT_EQ(range.groupFirst, groups);
			EXPECT_EQ(range.drawCountFirst, counts);
			groups += shadow ? 1u : 2u;
			counts += shadow ? 1u : 257u;
		}

		EXPECT_EQ(inputs.groupCapacity, groups);
		EXPECT_EQ(inputs.drawCountCapacity, counts);
		EXPECT_EQ(inputs.drawCountLimit, 4u);
	}

	TEST(SceneCullInputs, OneKindOfSlotsLeavesTheOtherEmpty) {
		const auto main = SlotLayout { .ranges = { SlotRange { .bin = 1u, .capacity = 4u } } };
		EXPECT_EQ(main.slotsOf(false), (std::pair { 0u, 4u }));
		EXPECT_EQ(main.slotsOf(true), (std::pair { 4u, 0u }));

		const auto shadow = SlotLayout { .ranges = { SlotRange { .bin = shadowSlotBit | 1u, .capacity = 4u } } };
		EXPECT_EQ(shadow.slotsOf(false), (std::pair { 0u, 0u }));
		EXPECT_EQ(shadow.slotsOf(true), (std::pair { 0u, 4u }));
	}

	TEST(SceneCullInputs, RootsHoldEveryBlockAndEscapedNodeOnce) {
		const auto nodes = cullNodeList();

		const auto inputs = makeCullInputs(fortyViews(), singles(40u), nodes);

		EXPECT_EQ(inputs.roots, (Vector<u32> { 3u, 7u, 9u, escapedNodeBit | 0u, escapedNodeBit | 1u }));
		ASSERT_EQ(inputs.escaped.size(), 2uz);
		EXPECT_EQ(inputs.escaped[1].first, 5u);
	}

	TEST(SceneCullInputs, ScanGroupsRoundUp) {
		EXPECT_EQ(scanGroups(0u), 0u);
		EXPECT_EQ(scanGroups(1u), 1u);
		EXPECT_EQ(scanGroups(scanGroupSlots), 1u);
		EXPECT_EQ(scanGroups(scanGroupSlots + 1u), 2u);
	}

	TEST(SceneCullInputsDeathTest, ItemsOfAViewPast32BitsAssert) {
		const auto views = std::array { viewAt(0.F) };
		auto nodes = NodeList {};
		nodes.unboundedDraws = { .pairs = 1uLL, .items = u64 { u32_max } + 1uLL };
		EXPECT_DEATH(std::ignore = makeCullInputs(views, singles(1u), nodes), "");
	}

	TEST(SceneCullInputsDeathTest, UnitAboveThePairLimitAsserts) {
		const auto views = std::array { viewAt(0.F) };
		auto nodes = NodeList {};
		nodes.unboundedDraws = { .pairs = 2uLL, .items = 2uLL };
		EXPECT_DEATH(std::ignore = makeCullInputs(views, singles(1u), nodes, 1uLL), "");
	}

	TEST(SceneCullInputsDeathTest, TooManySlotsForAViewAssert) {
		const auto views = std::array { viewAt(0.F) };
		auto nodes = NodeList {};
		nodes.slots.ranges = { SlotRange { .bin = 0u, .first = 0u, .used = 0u, .capacity = maxScanSlots + 1u } };
		EXPECT_DEATH(std::ignore = makeCullInputs(views, singles(1u), nodes), "");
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
