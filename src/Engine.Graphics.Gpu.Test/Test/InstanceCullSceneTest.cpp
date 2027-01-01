#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/CullGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::test::gpu;

using hg::engine::render::graph::CullChecks;
using hg::engine::render::graph::DrawGuard;

namespace {
	constexpr auto blockSizes = std::array { 1u, 63u, 64u, 65u, 256u };
	constexpr auto slotCount = 449u;
	constexpr auto geometryCount = 4u;
	// sections of each geometry, one after the other
	constexpr auto sectionCounts = std::array { 1u, 2u, 1u, 3u };
	// around the borders of an item, and one section with many
	constexpr auto indexCounts = std::array { 36u, 384u, 387u, 0u, 3000u, 1152u, 12u };
	// the highest material slot of an instance is `binCount`, it has no bins
	constexpr auto binCount = 8u;
	constexpr auto sceneViews = 40u;
	constexpr auto batchViews = 32u;
	constexpr auto bannedLayer = 0x10u;
	// spread over every block and the four loop steps of the last one
	constexpr auto escapedSlots = std::array { 30u, 100u, 150u, 200u, 300u, 390u, 420u, 440u, 448u };

	/** Why the reference drops an instance, in the order of the tests; eNone is visible. */
	enum class Reject : u8 {
		eHidden,
		eGeometry,
		eCaster,
		eExcluded,
		eLayers,
		eDistance,
		eSphere,
		ePlanes,
		eScreen,
		eNone
	};

	constexpr auto rejectCount = static_cast<std::size_t>(Reject::eNone) + 1uz;

	struct Verdict {
		Reject reason = Reject::eNone;
		/** A tested value is closer than 1 % to its border. */
		bool nearBorder = false;
	};

	struct Scene {
		CullScene tables {};
		Vector<InstanceBlock> blocks {};
		InstanceBlock escaped {};
		SlotLayout slots {};
	};

	/** What the reference expects of one pair; the items only count, their place is free. */
	struct ExpectedPair {
		u32 instance = 0u;
		u32 section = 0u;
		u32 slot = 0u;
		u32 items = 0u;

		[[nodiscard]] auto operator<=>(ref<const ExpectedPair>) const noexcept = default;
	};

	[[nodiscard]] ViewRecord makeSceneView(const u32 index_);

	/** Double precision reference of one instance against one view. */
	[[nodiscard]] Verdict judge(ref<const CullScene> scene_, const u32 slot_, ref<const ViewRecord> view_);

	[[nodiscard]] Scene makeScene();

	/** Appends copies of all instances with their own blocks; `times_` counts the original too. */
	void repeat(ref<Scene> scene_, const u32 times_);

	/** Gives the static blocks of the scene real bounds and lets them be culled; returns their node list. */
	[[nodiscard]] NodeList boundStatics(ref<Scene> scene_);

	[[nodiscard]] CullInputs makeInputs(ref<const Scene> scene_, const std::span<const u32> views_);

	[[nodiscard]] Vector<u32> firstViews(const u32 count_);

	/** Sorted; fails the test on a case near a border. */
	[[nodiscard]] Vector<u32> expectedSlots(ref<const Scene> scene_, ref<const ViewRecord> view_);

	/**
	 * The draw slots of every pair the scene can have; `without_` leaves one section out. Sections no geometry has all go
	 * into the bins of 1, to fill them.
	 */
	void addSlots(ref<Scene> scene_, const u32 without_ = u32_max);

	[[nodiscard]] DrawSlot keyOf(ref<const CullScene> scene_, const u32 instance_, const u32 section_, const bool shadow_);

	/** Pairs and items of one instance in a view with a visibility buffer. */
	[[nodiscard]] DrawCounts drawsOf(ref<const CullScene> scene_, const u32 instance_);

	/** Sorted; leaves out pairs without a draw slot. */
	[[nodiscard]] Vector<ExpectedPair> expectedPairs(ref<const Scene> scene_, ref<const ViewRecord> view_);

	/**
	 * Sorted pairs of one view without the marked ones. Fails the test unless the ranks of every slot count up from 0
	 * to its slot count, the items of no two pairs overlap and the slot counts add up.
	 */
	[[nodiscard]] Vector<ExpectedPair> listedPairs(
		ref<const CullScene> scene_,
		ref<const BatchResult> result_,
		ref<const CullViewRange> range_,
		ref<const DrawCursor> cursor_
	);

	/** What is wrong with the commands, draw counts and records one view got from the pairs of a phase. */
	[[nodiscard]] Vector<String> drawErrors(
		ref<const Scene> scene_,
		ref<const CullInputs> inputs_,
		ref<const BatchResult> result_,
		const u32 view_,
		const u32 phase_,
		const u32 pairEnd_,
		const u32 marked_
	);

	/** A second phase that draws some pairs of the last view again; makes room for them and the stale ones. */
	[[nodiscard]] DrawTest secondPhase(ref<const Scene> scene_, ref<CullInputs> inputs_);

	/** Commands, draw counts and records of one view hold exactly its checked pairs, without gaps in any bin. */
	void expectDraws(
		ref<const Scene> scene_,
		ref<const CullInputs> inputs_,
		ref<const BatchResult> result_,
		const u32 view_,
		ref<const DrawCursor> cursor_
	);

	void expectEveryReason(ref<const Scene> scene_, const u32 viewCount_);

	/** Every view of every batch lists what the reference lists and drops nothing. */
	void expectLists(ref<const Scene> scene_, ref<const CullInputs> inputs_, const std::span<const BatchResult> results_);

	/** What the counting shader adds up for one view. */
	[[nodiscard]] CullCounters expectedCounters(ref<const Scene> scene_, ref<const ViewRecord> view_);
}

namespace hg::test::gpu {
	class InstanceCullInstances :
		public CullGpu {
	protected:
		void expectViews(const u32 viewCount_);
	};

	TEST(InstanceCullReference, SceneKeepsClearOfTheBorders) {
		const auto scene = makeScene();
		const auto inputs = makeInputs(scene, firstViews(sceneViews));
		expectFitsTables(inputs, scene.blocks, &scene.tables);
		EXPECT_EQ(scene.blocks.size(), blockSizes.size());
		EXPECT_EQ(inputs.instanceCount, slotCount);

		auto bounded = scene;
		const auto limits = drawLimits(inputs.views, boundStatics(bounded));
		ASSERT_EQ(limits.size(), inputs.views.size());
		for (auto v = 0uz; v < limits.size(); ++v) {
			EXPECT_LE(expectedPairs(scene, inputs.views[v]).size(), limits[v].pairs) << "view " << v;
		}

		EXPECT_TRUE(std::ranges::any_of(
			limits,
			[&](ref<const DrawCounts> limit_) { return limit_.pairs < inputs.ranges[0].capacity; }
		));
		for (const auto count : { 5u, 21u, sceneViews }) {
			expectEveryReason(scene, count);
		}

		const auto main = expectedSlots(scene, inputs.views[0]);
		auto first = 0u;
		for (const auto size : blockSizes) {
			const auto found = std::ranges::lower_bound(main, first);
			ASSERT_NE(found, main.end()) << "instance blocks, block at " << first;
			EXPECT_LT(*found, first + size) << "instance blocks, block at " << first;
			first += size;
		}

		EXPECT_TRUE(std::ranges::any_of(
			escapedSlots,
			[&](const u32 slot_) { return std::ranges::binary_search(main, slot_); }
		));
		EXPECT_GT(expectedSlots(scene, makeSceneView(5u)).size(), 4uz);
	}

	TEST_F(InstanceCullInstances, OneView) {
		expectViews(1u);
	}

	TEST_F(InstanceCullInstances, MainViewAndFourCascades) {
		expectViews(5u);
	}

	TEST_F(InstanceCullInstances, TwentyOneViews) {
		expectViews(21u);
	}

	TEST_F(InstanceCullInstances, FortyViewsInTwoBatches) {
		expectViews(sceneViews);
	}

	TEST_F(InstanceCullInstances, DropsTheEntriesBeyondTheRange) {
		constexpr auto capacity = 4u;
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 0u, 5u, 6u });
		inputs.ranges[1].capacity = capacity;
		inputs.ranges[2].first = inputs.ranges[1].first + capacity;

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 3uz);

		for (auto v = 0uz; v < 3uz; ++v) {
			const auto expected = expectedPairs(scene, inputs.views[v]);
			const auto& cursor = results[0].cursors[v];
			const auto listed = listedPairs(scene.tables, results[0], inputs.ranges[v], cursor);
			EXPECT_EQ(cursor.pairs, expected.size()) << "view " << v;
			EXPECT_EQ(cursor.marked, 0u) << "view " << v;
			expectDraws(scene, inputs, results[0], static_cast<u32>(v), cursor);

			if (v != 1uz) {
				EXPECT_EQ(cursor.droppedPairs, 0u) << "view " << v;
				EXPECT_EQ(listed, expected) << "view " << v;
				continue;
			}

			ASSERT_GT(expected.size(), capacity);
			EXPECT_EQ(cursor.droppedPairs, expected.size() - capacity);
			EXPECT_EQ(listed.size(), capacity);
			EXPECT_EQ(std::ranges::adjacent_find(listed), listed.end());
			EXPECT_TRUE(std::ranges::includes(expected, listed));
		}
	}

	TEST_F(InstanceCullInstances, MarksThePairsWithoutItems) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 0u, 1u });
		const auto expected = expectedPairs(scene, inputs.views[0]);

		auto needed = 0u;
		for (const auto& pair : expected) {
			needed += pair.items;
		}

		inputs.ranges[0].itemCapacity = needed / 2u;
		// a shadow view takes no items
		inputs.ranges[1].itemCapacity = 0u;

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 2uz);

		const auto& cursor = results[0].cursors[0];
		const auto listed = listedPairs(scene.tables, results[0], inputs.ranges[0], cursor);
		EXPECT_EQ(cursor.pairs, expected.size());
		EXPECT_EQ(cursor.items, needed);
		EXPECT_EQ(cursor.droppedPairs, 0u);
		EXPECT_GT(cursor.marked, 0u);
		EXPECT_EQ(listed.size() + cursor.marked, expected.size());
		EXPECT_TRUE(std::ranges::includes(expected, listed));
		expectDraws(scene, inputs, results[0], 0u, cursor);
		expectDraws(scene, inputs, results[0], 1u, results[0].cursors[1]);

		EXPECT_EQ(results[0].cursors[1].marked, 0u);
		EXPECT_EQ(
			listedPairs(scene.tables, results[0], inputs.ranges[1], results[0].cursors[1]),
			expectedPairs(scene, inputs.views[1])
		);
	}

	TEST_F(InstanceCullInstances, MarksEveryPairWithoutAnItemCapacity) {
		auto scene = makeScene();
		// a pair without items only counts as too much behind another one
		for (auto& section : scene.tables.sections) {
			if (section.indexCount == 0u) {
				section.indexCount = 36u;
			}
		}

		auto inputs = makeInputs(scene, std::array { 0u });
		const auto expected = expectedPairs(scene, inputs.views[0]);
		auto needed = 0u;
		for (const auto& pair : expected) {
			needed += pair.items;
		}

		inputs.ranges[0].itemCapacity = 0u;
		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 1uz);

		const auto& cursor = results[0].cursors[0];
		EXPECT_EQ(cursor.pairs, expected.size());
		EXPECT_EQ(cursor.marked, expected.size());
		EXPECT_EQ(cursor.items, needed);
		EXPECT_TRUE(listedPairs(scene.tables, results[0], inputs.ranges[0], cursor).empty());
		expectDraws(scene, inputs, results[0], 0u, cursor);
	}

	TEST_F(InstanceCullInstances, CountsSectionsWithoutADrawSlot) {
		auto scene = makeScene();
		const auto complete = expectedPairs(scene, makeSceneView(0u)).size();
		addSlots(scene, 1u);
		const auto inputs = makeInputs(scene, firstViews(1u));
		const auto expected = expectedPairs(scene, inputs.views[0]);
		ASSERT_LT(expected.size(), complete);

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 1uz);
		const auto& cursor = results[0].cursors[0];
		EXPECT_EQ(cursor.misses, complete - expected.size());
		EXPECT_EQ(cursor.pairs, expected.size());
		EXPECT_EQ(listedPairs(scene.tables, results[0], inputs.ranges[0], cursor), expected);
		expectDraws(scene, inputs, results[0], 0u, cursor);
	}

	TEST_F(InstanceCullInstances, DrawsNothingWithoutSlots) {
		auto scene = makeScene();
		scene.slots = SlotLayout {};
		scene.tables.slotIndex.clear();
		scene.tables.slotIndex.resize(1uz);
		const auto inputs = makeInputs(scene, firstViews(2u));
		ASSERT_EQ(inputs.slotCountCapacity, 0u);

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 2uz);
		for (auto v = 0u; v < 2u; ++v) {
			EXPECT_EQ(results[0].cursors[v].pairs, 0u);
			EXPECT_GT(results[0].cursors[v].misses, 0u);
			expectDraws(scene, inputs, results[0], v, results[0].cursors[v]);
		}
	}

	TEST_F(InstanceCullInstances, SplitsTheCountsOfLargeBins) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, firstViews(5u));
		layOutDraws(inputs, scene.slots, 1u);

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
		// a bin that fills more than one draw
		EXPECT_TRUE(std::ranges::any_of(inputs.drawBins, [&](ref<const DrawBin> bin_) {
			return bin_.capacity > 1u && results[0].drawCounts[bin_.countFirst + 1u] != 0u;
		}));
	}

	TEST_F(InstanceCullInstances, BinsReachOverTheScanGroups) {
		auto scene = makeScene();
		scene.tables.sections.resize(3000uz);
		addSlots(scene);
		const auto inputs = makeInputs(scene, firstViews(5u));
		ASSERT_GT(inputs.ranges[0].slotCount, 3u * scanGroupSlots);

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
	}

	// Slots without a key count too, so one stretched range reaches two scan groups per chunk of the prefix sums.
	TEST_F(InstanceCullInstances, PrefixSumsTakeMoreThanOneScanGroupPerChunk) {
		constexpr auto added = 400u * scanGroupSlots;
		constexpr auto chunkBorder = 360u * scanGroupSlots;

		auto scene = makeScene();
		// bin 0 has the first section of every geometry
		const auto stretched = scene.slots.ranges.begin();
		ASSERT_EQ(stretched->first, 0u);
		const auto end = stretched->capacity;

		auto seen = Vector<u32> {};
		for (const auto& pair : expectedPairs(scene, makeSceneView(0u))) {
			if (pair.slot < end && not std::ranges::contains(seen, pair.slot)) {
				seen.push_back(pair.slot);
			}
		}

		ASSERT_GE(seen.size(), 3uz);

		// both groups of one chunk, and the first group of the next
		const auto places = std::array {
			std::pair { seen[0], chunkBorder - scanGroupSlots - 1u },
			std::pair { seen[1], chunkBorder - 1u },
			std::pair { seen[2], chunkBorder }
		};
		const auto moved = [&](const u32 slot_) {
			const auto place = std::ranges::find(places, slot_, &std::pair<u32, u32>::first);
			return place != places.end() ? place->second : slot_ < end ? slot_ : slot_ + added;
		};

		auto drawSlots = Vector<DrawSlot>(scene.tables.drawSlots.size() + added);
		for (auto slot = 0u; slot < scene.tables.drawSlots.size(); ++slot) {
			drawSlots[moved(slot)] = scene.tables.drawSlots[slot];
		}

		scene.tables.drawSlots = std::move(drawSlots);
		for (auto& entry : scene.tables.slotIndex) {
			if (entry.next != 0u) {
				entry.next = moved(entry.next - 1u) + 1u;
			}
		}

		stretched->capacity += added;
		for (auto range = std::next(stretched); range != scene.slots.ranges.end(); ++range) {
			range->first += added;
		}

		const auto inputs = makeInputs(scene, firstViews(2u));
		ASSERT_GT(inputs.ranges[0].slotCount, 256u * scanGroupSlots);
		ASSERT_LE(inputs.ranges[0].slotCount, 512u * scanGroupSlots);
		const auto pairs = expectedPairs(scene, inputs.views[0]);
		for (const auto place : places | std::views::values) {
			ASSERT_TRUE(std::ranges::contains(pairs, place, &ExpectedPair::slot));
		}

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
	}

	void InstanceCullInstances::expectViews(const u32 viewCount_) {
		const auto scene = makeScene();
		const auto inputs = makeInputs(scene, firstViews(viewCount_));
		if (viewCount_ >= 5u) {
			expectEveryReason(scene, viewCount_);
		}

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
	}

	TEST_F(InstanceCullInstances, CountsWhyInstancesAreRejected) {
		auto scene = makeScene();
		// only the flag check of the direct path keeps an escaped slot, also in its block, from being counted twice
		scene.tables.refs[scene.tables.escapedSlots[0]].flags &= ~static_cast<u32>(InstanceFlag::eVisible);
		const auto inputs = makeInputs(scene, firstViews(5u));
		expectEveryReason(scene, 5u);

		const auto results = cull(
			inputs,
			scene.blocks,
			static_cast<u32>(scene.blocks.size()),
			&scene.tables,
			CullChecks::eCount
		);
		expectLists(scene, inputs, results);

		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].counters.size(), 5uz);
		for (auto v = 0u; v < 5u; ++v) {
			const auto expected = expectedCounters(scene, inputs.views[v]);
			const auto& counted = results[0].counters[v];
			EXPECT_EQ(counted.flags, expected.flags) << "view " << v;
			EXPECT_EQ(counted.layers, expected.layers) << "view " << v;
			EXPECT_EQ(counted.distance, expected.distance) << "view " << v;
			EXPECT_EQ(counted.volume, expected.volume) << "view " << v;
			EXPECT_EQ(counted.size, expected.size) << "view " << v;
			EXPECT_EQ(counted.duplicates, 0u) << "view " << v;
		}
	}

	TEST_F(InstanceCullInstances, FindsADuplicatedNode) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, firstViews(1u));
		// block 0 holds one instance, which the camera sees
		inputs.roots.push_back(0u);
		const auto expected = expectedPairs(scene, inputs.views[0]).size() + drawsOf(scene.tables, 0u).pairs;
		ASSERT_LE(expected, inputs.ranges[0].capacity);

		const auto results = cull(
			inputs,
			scene.blocks,
			static_cast<u32>(scene.blocks.size()),
			&scene.tables,
			CullChecks::eCount
		);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 1uz);
		ASSERT_EQ(results[0].counters.size(), 1uz);
		EXPECT_EQ(results[0].cursors[0].pairs, expected);
		EXPECT_EQ(results[0].cursors[0].droppedPairs, 0u);
		EXPECT_EQ(results[0].counters[0].duplicates, 1u);
	}

	TEST_F(InstanceCullInstances, DrawsTenThousandInstances) {
		auto scene = makeScene();
		repeat(scene, 23u);
		ASSERT_GE(scene.tables.refs.size(), 10000uz);

		const auto inputs = makeInputs(scene, firstViews(4u));
		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
	}

	TEST_F(InstanceCullInstances, TwoPhasesShareThePairList) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 1u, 0u });
		const auto test = secondPhase(scene, inputs);
		const auto blocks = static_cast<u32>(scene.blocks.size());

		const auto results = cull(inputs, scene.blocks, blocks, &scene.tables, CullChecks::eNone, test);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].cursors.size(), 2uz);
		ASSERT_FALSE(test.second.empty());
		ASSERT_NE(test.second.size() % 64uz, 0uz);

		for (auto v = 0u; v < 2u; ++v) {
			const auto& cursor = results[0].cursors[v];
			const auto first = static_cast<u32>(expectedPairs(scene, inputs.views[v]).size());
			const auto added = v == test.view ? static_cast<u32>(test.second.size()) : 0u;
			EXPECT_EQ(cursor.pairs, first + added);
			EXPECT_TRUE(drawErrors(scene, inputs, results[0], v, 0u, first, 0u).empty()) << "view " << v;
			EXPECT_TRUE(drawErrors(scene, inputs, results[0], v, 1u, first + added, 0u).empty()) << "view " << v;
		}

		EXPECT_EQ(std::ranges::count(results[0].records, staleInstance, &DrawRecord::instance), 0);
	}

	TEST_F(InstanceCullInstances, WithoutTheScatterEndStalePairsAreDrawn) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 1u, 0u });
		auto test = secondPhase(scene, inputs);
		test.removed = DrawGuard::eScatterEnd;
		const auto blocks = static_cast<u32>(scene.blocks.size());

		const auto results = cull(inputs, scene.blocks, blocks, &scene.tables, CullChecks::eNone, test);
		ASSERT_EQ(results.size(), 1uz);
		EXPECT_GT(std::ranges::count(results[0].records, staleInstance, &DrawRecord::instance), 0);
	}

	TEST_F(InstanceCullInstances, ACursorResetBetweenPhasesFaults) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 1u, 0u });
		auto test = secondPhase(scene, inputs);
		test.resetCursors = true;
		const auto blocks = static_cast<u32>(scene.blocks.size());

		const auto results = cull(inputs, scene.blocks, blocks, &scene.tables, CullChecks::eNone, test);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_GT(results[0].phases[test.view][1].pairs, test.second.size());
		EXPECT_EQ(results[0].phases[test.view][1].faults, 0u);
		EXPECT_EQ(results[0].phases[test.view][2].faults, 1u);
		// no scatter thread ran for the lost pairs
		EXPECT_EQ(results[0].phases[test.view][2].pairs, results[0].phases[test.view][1].pairs);
	}

	TEST_F(InstanceCullInstances, RanksBeforeTheItemsFault) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 0u });
		inputs.ranges[0].itemCapacity /= 64u;
		const auto blocks = static_cast<u32>(scene.blocks.size());

		const auto results = cull(
			inputs, scene.blocks, blocks, &scene.tables, CullChecks::eNone,
			DrawTest { .removed = DrawGuard::eItemsBeforeRank }
		);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_GT(results[0].cursors[0].marked, 0u);
		EXPECT_EQ(results[0].phases[0][1].faults, 1u);
	}

	TEST_F(InstanceCullInstances, CountsSectionsOutsideTheTables) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 0u });
		const auto limit = static_cast<u32>(indexCounts.size()) / 2u;
		inputs.ranges[0].sectionCount = limit;
		const auto blocks = static_cast<u32>(scene.blocks.size());

		auto expected = expectedPairs(scene, inputs.views[0]);
		const auto complete = expected.size();
		std::erase_if(expected, [&](ref<const ExpectedPair> pair_) { return pair_.section >= limit; });
		ASSERT_LT(expected.size(), complete);

		const auto results = cull(inputs, scene.blocks, blocks, &scene.tables, CullChecks::eCount);
		ASSERT_EQ(results.size(), 1uz);
		EXPECT_EQ(results[0].counters[0].sections, complete - expected.size());
		EXPECT_EQ(listedPairs(scene.tables, results[0], inputs.ranges[0], results[0].cursors[0]), expected);
	}

	TEST_F(InstanceCullInstances, StaysWithinTheDrawLimits) {
		auto scene = makeScene();
		const auto nodes = boundStatics(scene);

		auto views = Vector<ViewRecord> {};
		auto units = Vector<BatchUnit> {};
		for (auto v = 0u; v < 21u; ++v) {
			views.push_back(makeSceneView(v));
			units.emplace_back(0u, v, 1u);
		}

		auto inputs = makeCullInputs(views, units, nodes);
		inputs.geometryCount = geometryCount;
		inputs.instanceCount = slotCount;

		const auto limits = drawLimits(views, nodes);
		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);

		for (auto b = 0uz; b < results.size(); ++b) {
			for (auto v = 0uz; v < results[b].cursors.size(); ++v) {
				const auto view = inputs.batches[b].firstView + v;
				const auto& limit = limits[inputs.viewOf[view]];
				EXPECT_LE(results[b].cursors[v].pairs, limit.pairs) << "view " << inputs.viewOf[view];
				EXPECT_LE(results[b].cursors[v].items, limit.items) << "view " << inputs.viewOf[view];
			}
		}
	}
}

/**/

namespace {
	ViewRecord makeSceneView(const u32 index_) {
		auto view = makeView(index_ % templateViews);
		const auto shadow = (view.flags & 15u) == static_cast<u32>(ViewKind::eShadow);
		view.projScale = shadow ? 3.F : 100.F;
		if (shadow) {
			view.flags |= static_cast<u32>(ViewFlag::eOrthographic);
		}

		view.excludeMask = bannedLayer;
		if (index_ % 5u == 2u) {
			view.includeMask = 0x3u;
			view.excludeMask = bannedLayer | 0x4u;
		}

		view.minScreenSizeScale = 1.F + 0.5F * static_cast<f32>(index_ % 3u);
		if (index_ % 4u == 3u) {
			view.distanceOrigin = math::fvec3 { 4.F, -2.F, -6.F };
		}

		if (index_ % templateViews == 4u) {
			view.sphere = math::fvec4 { 0.F, 0.F, -50.F, 120.F };
		}

		return view;
	}

	Verdict judge(ref<const CullScene> scene_, const u32 slot_, ref<const ViewRecord> view_) {
		const auto& refs = scene_.refs[slot_];
		const auto& transform = scene_.transforms[slot_];
		const auto shadow = (view_.flags & 15u) == static_cast<u32>(ViewKind::eShadow);

		if ((refs.flags & static_cast<u32>(InstanceFlag::eVisible)) == 0u) {
			return Verdict { .reason = Reject::eHidden, .nearBorder = false };
		}

		if (refs.geometry.index >= geometryCount) {
			return Verdict { .reason = Reject::eGeometry, .nearBorder = false };
		}

		if (shadow && (refs.flags & static_cast<u32>(InstanceFlag::eCastShadow)) == 0u) {
			return Verdict { .reason = Reject::eCaster, .nearBorder = false };
		}

		if ((refs.layerMask & view_.excludeMask) != 0u) {
			return Verdict { .reason = Reject::eExcluded, .nearBorder = false };
		}

		if ((refs.layerMask & view_.includeMask) == 0u) {
			return Verdict { .reason = Reject::eLayers, .nearBorder = false };
		}

		// world box of the 8 transformed corners, relative to the camera
		const auto& geometry = scene_.geometries[refs.geometry.index];
		const auto rows = std::array { transform.row0, transform.row1, transform.row2 };
		const auto cells = std::array { transform.cell.x, transform.cell.y, transform.cell.z };
		auto low = std::array<f64, 3> {};
		auto high = std::array<f64, 3> {};
		low.fill(std::numeric_limits<f64>::infinity());
		high.fill(-std::numeric_limits<f64>::infinity());

		for (auto corner = 0u; corner < 8u; ++corner) {
			const auto x = f64 { (corner & 1u) != 0u ? geometry.localMax.x : geometry.localMin.x };
			const auto y = f64 { (corner & 2u) != 0u ? geometry.localMax.y : geometry.localMin.y };
			const auto z = f64 { (corner & 4u) != 0u ? geometry.localMax.z : geometry.localMin.z };
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				const auto& row = rows[axis];
				const auto at = cells[axis] * cellSize - eye[axis] + f64 { row.w } +
					f64 { row.x } * x + f64 { row.y } * y + f64 { row.z } * z;
				low[axis] = std::min(low[axis], at);
				high[axis] = std::max(high[axis], at);
			}
		}

		const auto centre = std::array {
			(low[0] + high[0]) * 0.5, (low[1] + high[1]) * 0.5, (low[2] + high[2]) * 0.5
		};

		const auto radius = 0.5 * std::hypot(high[0] - low[0], high[1] - low[1], high[2] - low[2]);
		const auto range = std::hypot(centre[0], centre[1], centre[2]);

		auto near = false;
		const auto within = [&](const f64 slack_, const f64 scale_) {
			near = near || std::abs(slack_) < 0.01 * scale_;
			return slack_ >= 0.;
		};

		const auto distanceTo = [&](const f64 x_, const f64 y_, const f64 z_) {
			const auto point = std::array { x_, y_, z_ };
			auto gaps = std::array<f64, 3> {};
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				gaps[axis] = std::max({ low[axis] - point[axis], point[axis] - high[axis], 0. });
			}

			return std::hypot(gaps[0], gaps[1], gaps[2]);
		};

		const auto word = scene_.geometryClasses[refs.geometry.index / 4u];
		const auto& limits = scene_.classes[(word >> ((refs.geometry.index % 4u) * 8u)) & 255u];

		const auto maxDistance = f64 { shadow ? limits.shadowMaxDistance : limits.maxDistance };
		if (maxDistance > 0.) {
			const auto limit = maxDistance * f64 { view_.cullDistanceScale };
			const auto& origin = view_.distanceOrigin;
			if (not within(limit - distanceTo(f64 { origin.x }, f64 { origin.y }, f64 { origin.z }), limit)) {
				return Verdict { .reason = Reject::eDistance, .nearBorder = near };
			}
		}

		const auto& sphere = view_.sphere;
		const auto reach = f64 { sphere.w };
		const auto away = distanceTo(f64 { sphere.x }, f64 { sphere.y }, f64 { sphere.z });
		if (std::isfinite(reach) && not within(reach - away, reach)) {
			return Verdict { .reason = Reject::eSphere, .nearBorder = near };
		}

		for (const auto& plane : view_.frustum) {
			const auto slack = f64 { plane.w } +
				std::max(f64 { plane.x } * low[0], f64 { plane.x } * high[0]) +
				std::max(f64 { plane.y } * low[1], f64 { plane.y } * high[1]) +
				std::max(f64 { plane.z } * low[2], f64 { plane.z } * high[2]);
			if (not within(slack, std::max(range, 1.))) {
				return Verdict { .reason = Reject::ePlanes, .nearBorder = near };
			}
		}

		const auto orthographic = (view_.flags & static_cast<u32>(ViewFlag::eOrthographic)) != 0u;
		const auto smallest = f64 { limits.minScreenSize } * f64 { view_.minScreenSizeScale };
		if (smallest > 0. && (orthographic || not within(radius - range, radius))) {
			const auto size = radius * f64 { view_.projScale } / (orthographic ? 1. : range);
			if (not within(size - smallest, smallest)) {
				return Verdict { .reason = Reject::eScreen, .nearBorder = near };
			}
		}

		return Verdict { .reason = Reject::eNone, .nearBorder = near };
	}

	Scene makeScene() {
		constexpr auto layers = std::array { 1u, 2u, 5u, 8u, bannedLayer | 1u, 1u };
		constexpr auto boxes = std::array {
			std::pair { std::array { 0.F, 0.F, 0.F }, std::array { 2.F, 1.F, 1.F } },
			std::pair { std::array { -0.5F, 1.F, -1.F }, std::array { 1.5F, 2.F, 0.5F } },
			std::pair { std::array { 1.F, -2.F, 0.F }, std::array { 3.F, 0.F, 4.F } },
			std::pair { std::array { -2.F, -0.5F, 0.5F }, std::array { -1.F, 0.5F, 1.5F } }
		};

		auto scene = Scene {};
		auto& tables = scene.tables;
		for (const auto& [low, high] : boxes) {
			auto entry = GeometryEntry {};
			entry.localMin = math::fvec3 { low[0], low[1], low[2] };
			entry.localMax = math::fvec3 { high[0], high[1], high[2] };
			entry.sectionCount = sectionCounts[tables.geometries.size()];
			entry.payload[0] = static_cast<u32>(tables.sections.size());
			for (auto i = 0u; i < entry.sectionCount; ++i) {
				const auto section = static_cast<u32>(tables.sections.size());
				tables.sections.emplace_back(section * 7u, indexCounts[section], static_cast<s32>(section) - 3);
			}

			tables.geometries.push_back(entry);
		}

		// geometry n has class n
		tables.geometryClasses.push_back(0x03020100u);
		tables.classes = {
			CullClass { .maxDistance = 0.F, .minScreenSize = 0.F, .shadowMaxDistance = 0.F, .lodBias = 0.F },
			CullClass { .maxDistance = 60.F, .minScreenSize = 0.F, .shadowMaxDistance = 0.F, .lodBias = 0.F },
			CullClass { .maxDistance = 120.F, .minScreenSize = 0.F, .shadowMaxDistance = 30.F, .lodBias = 0.F },
			CullClass { .maxDistance = 0.F, .minScreenSize = 4.F, .shadowMaxDistance = 0.F, .lodBias = 0.F }
		};

		// one section in two bins, and different bins for shadow views
		for (auto i = 0u; i < binCount; ++i) {
			tables.slotBins.emplace_back(static_cast<u16>(i % 3u), static_cast<u16>(i % 2u));
		}

		tables.escapedSlots.assign(escapedSlots.begin(), escapedSlots.end());

		auto views = Vector<ViewRecord> {};
		for (auto v = 0u; v < sceneViews; ++v) {
			views.push_back(makeSceneView(v));
		}

		auto generator = std::mt19937 { 20261230u };
		const auto unit = [&] { return static_cast<f64>(generator()) / 4294967296.; };

		tables.transforms.resize(slotCount);
		tables.refs.resize(slotCount);
		for (auto slot = 0u; slot < slotCount; ++slot) {
			const auto escaped = std::ranges::contains(escapedSlots, slot);
			auto& refs = tables.refs[slot];
			refs.geometry.index = slot % geometryCount;
			refs.flags = static_cast<u32>(InstanceFlag::eVisible) | static_cast<u32>(InstanceFlag::eCastShadow);
			refs.layerMask = layers[(slot / geometryCount) % layers.size()];
			refs.materialBase = (slot % 3u) * 3u;
			if (slot % 5u == 1u) {
				refs.flags |= static_cast<u32>(InstanceFlag::eMirrored);
			}

			if (escaped) {
				refs.flags |= static_cast<u32>(InstanceFlag::eEscaped);
				refs.layerMask = 1u;

			} else {
				if (slot % 17u == 5u) {
					refs.flags &= ~static_cast<u32>(InstanceFlag::eVisible);
				}

				if (slot % 11u == 3u) {
					refs.flags &= ~static_cast<u32>(InstanceFlag::eCastShadow);
				}

				if (slot % 29u == 7u) {
					refs.geometry.index = geometryCount + 3u;
				}
			}

			// rotation about z and x, then a non-uniform scale
			const auto a = 0.7 * slot;
			const auto b = 0.37 * slot;
			const auto scale = std::array { 1. + 0.5 * (slot % 3u), 0.5 + 0.4 * (slot % 4u), 1. + (slot % 2u) };
			const auto rotation = std::array {
				std::array { std::cos(a), -std::sin(a) * std::cos(b), std::sin(a) * std::sin(b) },
				std::array { std::sin(a), std::cos(a) * std::cos(b), -std::cos(a) * std::sin(b) },
				std::array { 0., std::sin(b), std::cos(b) }
			};

			const auto row = [&](const std::size_t axis_, const f64 translation_) {
				return math::fvec4 {
					static_cast<f32>(rotation[axis_][0] * scale[0]),
					static_cast<f32>(rotation[axis_][1] * scale[1]),
					static_cast<f32>(rotation[axis_][2] * scale[2]),
					static_cast<f32>(translation_)
				};
			};

			auto& transform = tables.transforms[slot];
			const auto cellX = slot % 50u == 0u ? 1 : 0;
			transform.cell = math::ivec3 { cellX, 0, 0 };

			// draws positions until no view has this instance near a border
			auto clear = false;
			for (auto attempt = 0u; attempt < 1000u && not clear; ++attempt) {
				const auto x = unit() * 120. - 60.;
				const auto y = unit() * 120. - 60.;
				const auto z = 30. - unit() * 180.;
				transform.row0 = row(0uz, eye[0] + x - cellX * cellSize);
				transform.row1 = row(1uz, eye[1] + y);
				transform.row2 = row(2uz, eye[2] + z);

				clear = std::ranges::none_of(
					views,
					[&](ref<const ViewRecord> view_) { return judge(tables, slot, view_).nearBorder; }
				);
				// the block of one entry is one the camera sees
				clear = clear && (slot != 0u || judge(tables, slot, views[0]).reason == Reject::eNone);
			}

			EXPECT_TRUE(clear) << "no position for slot " << slot;
		}

		constexpr auto distanceInfinity = 0x7C00u << 16u;
		constexpr auto noCull = static_cast<u32>(BlockFlag::eNoBlockCull);
		auto block = InstanceBlock {};
		for (const auto size : blockSizes) {
			block.count = size | distanceInfinity;
			block.flags = noCull | static_cast<u32>(BlockFlag::eStatic) | distanceInfinity;
			scene.blocks.push_back(block);
			block.first += size;
		}

		scene.escaped.count = static_cast<u32>(escapedSlots.size()) | distanceInfinity;
		scene.escaped.flags = noCull | static_cast<u32>(BlockFlag::eIndirect) |
			static_cast<u32>(BlockFlag::eEscapedList) | distanceInfinity;
		addSlots(scene);
		return scene;
	}

	void repeat(ref<Scene> scene_, const u32 times_) {
		auto& tables = scene_.tables;
		const auto transforms = tables.transforms;
		const auto refs = tables.refs;
		const auto blocks = scene_.blocks;
		for (auto i = 1u; i < times_; ++i) {
			const auto first = i * slotCount;
			tables.transforms.append_range(transforms);
			tables.refs.append_range(refs);

			for (auto block : blocks) {
				block.first += first;
				scene_.blocks.push_back(block);
			}

			for (const auto slot : escapedSlots) {
				tables.escapedSlots.push_back(first + slot);
			}
		}

		// one block holds all escaped instances
		ASSERT_LE(tables.escapedSlots.size(), 256uz);
		scene_.escaped.count += (times_ - 1u) * static_cast<u32>(escapedSlots.size());
	}

	NodeList boundStatics(ref<Scene> scene_) {
		const auto& tables = scene_.tables;
		auto nodes = NodeList {};
		for (auto i = 0u; i < scene_.blocks.size(); ++i) {
			auto& block = scene_.blocks[i];
			auto node = StaticNode {};
			const auto size = block.count & 511u;
			for (auto slot = block.first; slot < block.first + size; ++slot) {
				const auto& refs = tables.refs[slot];
				if (std::ranges::contains(escapedSlots, slot)) {
					continue;
				}

				if (refs.geometry.index >= geometryCount) {
					continue;
				}

				node.draws += drawsOf(tables, slot);

				const auto& transform = tables.transforms[slot];
				const auto& geometry = tables.geometries[refs.geometry.index];
				const auto rows = std::array { transform.row0, transform.row1, transform.row2 };
				const auto cells = std::array { transform.cell.x, transform.cell.y, transform.cell.z };
				for (auto corner = 0u; corner < 8u; ++corner) {
					const auto x = (corner & 1u) != 0u ? geometry.localMax.x : geometry.localMin.x;
					const auto y = (corner & 2u) != 0u ? geometry.localMax.y : geometry.localMin.y;
					const auto z = (corner & 4u) != 0u ? geometry.localMax.z : geometry.localMin.z;
					for (auto axis = 0uz; axis < 3uz; ++axis) {
						const auto& row = rows[axis];
						const auto at = static_cast<f32>(cells[axis] * cellSize) + row.w + row.x * x + row.y * y + row.z * z;
						node.bounds.min[axis] = std::min(node.bounds.min[axis], at - 0.01F);
						node.bounds.max[axis] = std::max(node.bounds.max[axis], at + 0.01F);
					}
				}
			}

			block.min = node.bounds.min;
			block.max = node.bounds.max;
			block.flags &= ~static_cast<u32>(BlockFlag::eNoBlockCull);
			nodes.blocks.push_back(i);
			nodes.statics.push_back(node);
		}

		nodes.escaped.push_back(scene_.escaped);
		for (const auto slot : escapedSlots) {
			nodes.unboundedDraws += drawsOf(tables, slot);
		}

		nodes.slots = scene_.slots;
		return nodes;
	}

	CullInputs makeInputs(ref<const Scene> scene_, const std::span<const u32> views_) {
		const auto count = static_cast<u32>(views_.size());
		auto inputs = CullInputs {};
		auto all = DrawCounts {};
		for (auto slot = 0u; slot < scene_.tables.refs.size(); ++slot) {
			all += drawsOf(scene_.tables, slot);
		}

		const auto pairs = static_cast<u32>(all.pairs);
		for (auto v = 0u; v < count; ++v) {
			inputs.views.push_back(makeSceneView(views_[v]));
			inputs.ranges.emplace_back((v % batchViews) * pairs, pairs, static_cast<u32>(all.items));
		}

		layOutDraws(inputs, scene_.slots);
		for (auto& range : inputs.ranges) {
			range.sectionCount = static_cast<u32>(scene_.tables.sections.size());
		}

		for (auto first = 0u; first < count; first += batchViews) {
			inputs.batches.emplace_back(first / batchViews, first, std::min(batchViews, count - first));
		}

		for (auto i = 0u; i < scene_.blocks.size(); ++i) {
			inputs.roots.push_back(i);
		}

		inputs.roots.push_back(escapedNodeBit | 0u);
		inputs.escaped.push_back(scene_.escaped);
		inputs.pairCapacity = std::min(count, batchViews) * pairs;
		inputs.geometryCount = geometryCount;
		inputs.instanceCount = static_cast<u32>(scene_.tables.refs.size());
		return inputs;
	}

	Vector<u32> firstViews(const u32 count_) {
		auto views = Vector<u32>(count_, 0u);
		std::iota(views.begin(), views.end(), 0u);
		return views;
	}

	Vector<u32> expectedSlots(ref<const Scene> scene_, ref<const ViewRecord> view_) {
		auto slots = Vector<u32> {};
		for (auto slot = 0u; slot < scene_.tables.refs.size(); ++slot) {
			const auto [reason, nearBorder] = judge(scene_.tables, slot, view_);
			EXPECT_FALSE(nearBorder) << "slot " << slot << " is too close to a border";
			if (reason == Reject::eNone) {
				slots.push_back(slot);
			}
		}

		return slots;
	}

	void addSlots(ref<Scene> scene_, const u32 without_) {
		auto& tables = scene_.tables;
		auto keys = Vector<DrawSlot> {};
		for (auto slot = 0u; slot < slotCount; ++slot) {
			if (tables.refs[slot].geometry.index >= geometryCount) {
				continue;
			}

			const auto& geometry = tables.geometries[tables.refs[slot].geometry.index];
			for (auto i = 0u; i < geometry.sectionCount; ++i) {
				if (geometry.payload[0] + i != without_) {
					keys.push_back(keyOf(tables, slot, geometry.payload[0] + i, false));
					keys.push_back(keyOf(tables, slot, geometry.payload[0] + i, true));
				}
			}
		}

		for (auto section = static_cast<u32>(indexCounts.size()); section < tables.sections.size(); ++section) {
			keys.emplace_back(section, slotBinOf(1u, false, false));
			keys.emplace_back(section, slotBinOf(1u, false, true));
		}

		auto slots = DrawSlots {};
		std::ignore = slots.add(keys);
		tables.drawSlots.assign_range(slots.slots());
		tables.slotIndex.assign_range(slots.index());
		scene_.slots = SlotLayout {
			.ranges = {},
			.indexCapacity = static_cast<u32>(slots.index().size()),
			.binCount = binCount
		};
		scene_.slots.ranges.assign_range(slots.ranges());
	}

	DrawSlot keyOf(ref<const CullScene> scene_, const u32 instance_, const u32 section_, const bool shadow_) {
		const auto& refs = scene_.refs[instance_];
		const auto material = refs.materialBase + section_ - scene_.geometries[refs.geometry.index].payload[0];
		const auto bins = material < binCount ? scene_.slotBins[material] : SlotBins {};
		const auto mirrored = (refs.flags & static_cast<u32>(InstanceFlag::eMirrored)) != 0u;
		return DrawSlot {
			.section = section_,
			.bin = slotBinOf(shadow_ ? bins.shadowBin : bins.visBin, mirrored, shadow_)
		};
	}

	DrawCounts drawsOf(ref<const CullScene> scene_, const u32 instance_) {
		auto draws = DrawCounts {};
		const auto index = scene_.refs[instance_].geometry.index;
		if (index >= geometryCount) {
			return draws;
		}

		const auto& geometry = scene_.geometries[index];
		for (const auto& section : std::span { scene_.sections }.subspan(geometry.payload[0], geometry.sectionCount)) {
			draws += DrawCounts { .pairs = 1uLL, .items = itemsOf(section.indexCount) };
		}

		return draws;
	}

	Vector<ExpectedPair> expectedPairs(ref<const Scene> scene_, ref<const ViewRecord> view_) {
		const auto& tables = scene_.tables;
		const auto shadow = (view_.flags & 15u) == static_cast<u32>(ViewKind::eShadow);
		auto pairs = Vector<ExpectedPair> {};
		for (const auto instance : expectedSlots(scene_, view_)) {
			const auto& geometry = tables.geometries[tables.refs[instance].geometry.index];
			for (auto i = 0u; i < geometry.sectionCount; ++i) {
				const auto section = geometry.payload[0] + i;
				const auto key = keyOf(tables, instance, section, shadow);
				const auto entry = std::ranges::find_if(
					tables.slotIndex,
					[&](ref<const SlotIndexEntry> entry_) {
						return entry_.next != 0u && entry_.section == key.section && entry_.bin == key.bin;
					}
				);
				if (entry != tables.slotIndex.end()) {
					const auto items = shadow ? 0u : itemsOf(tables.sections[section].indexCount);
					pairs.emplace_back(instance, section, entry->next - 1u, items);
				}
			}
		}

		return pairs;
	}

	Vector<ExpectedPair> listedPairs(
		ref<const CullScene> scene_,
		ref<const BatchResult> result_,
		ref<const CullViewRange> range_,
		ref<const DrawCursor> cursor_
	) {
		const auto listed = std::min(cursor_.pairs, range_.capacity);
		auto pairs = Vector<ExpectedPair> {};
		if (u64 { range_.first } + listed > result_.pairs.size()) {
			ADD_FAILURE() << "the range ends behind the pair buffer";
			return pairs;
		}

		auto marked = 0u;
		auto ranks = Vector<std::pair<u32, u32>> {};
		auto items = Vector<std::pair<u32, u32>> {};
		for (const auto& pair : std::span { result_.pairs }.subspan(range_.first, listed)) {
			if (pair.slot == markedSlot) {
				++marked;
				continue;
			}

			if (pair.slot < range_.slotFirst || pair.slot >= range_.slotFirst + range_.slotCount) {
				ADD_FAILURE() << "slot " << pair.slot << " belongs to another view kind";
				continue;
			}

			const auto section = scene_.drawSlots[pair.slot].section;
			const auto shadow = pair.itemBase == u32_max;
			const auto count = shadow ? 0u : itemsOf(indexCounts[section]);
			pairs.emplace_back(pair.instance, section, pair.slot, count);
			ranks.emplace_back(pair.slot, pair.rank);
			if (count != 0u) {
				items.emplace_back(pair.itemBase, count);
			}
		}

		EXPECT_EQ(marked, cursor_.marked);

		std::ranges::sort(ranks);
		auto expected = Vector<std::pair<u32, u32>> {};
		for (auto i = 0u; i < range_.slotCount; ++i) {
			for (auto rank = 0u; rank < result_.slotCounts[range_.countFirst + i]; ++rank) {
				expected.emplace_back(range_.slotFirst + i, rank);
			}
		}

		EXPECT_EQ(ranks, expected);

		std::ranges::sort(items);
		auto end = 0u;
		for (const auto& [base, count] : items) {
			EXPECT_GE(base, end) << "items of two pairs overlap";
			end = base + count;
		}

		EXPECT_LE(end, range_.itemCapacity);
		std::ranges::sort(pairs);
		return pairs;
	}

	void expectLists(ref<const Scene> scene_, ref<const CullInputs> inputs_, const std::span<const BatchResult> results_) {
		ASSERT_EQ(results_.size(), inputs_.batches.size());

		for (auto b = 0uz; b < results_.size(); ++b) {
			const auto& batch = inputs_.batches[b];
			ASSERT_EQ(results_[b].cursors.size(), batch.viewCount);

			for (auto v = 0u; v < batch.viewCount; ++v) {
				const auto view = batch.firstView + v;
				const auto expected = expectedPairs(scene_, inputs_.views[view]);
				const auto& cursor = results_[b].cursors[v];
				const auto listed = listedPairs(scene_.tables, results_[b], inputs_.ranges[view], cursor);
				EXPECT_EQ(cursor.pairs, expected.size()) << "view " << view;
				EXPECT_LE(cursor.pairs, inputs_.ranges[view].capacity) << "view " << view;
				EXPECT_EQ(cursor.droppedPairs, 0u) << "view " << view;
				EXPECT_EQ(cursor.marked, 0u) << "view " << view;
				EXPECT_EQ(cursor.misses, 0u) << "view " << view;
				// equality also means: escaped instances once, no slot of an excluded layer
				EXPECT_EQ(listed, expected) << "view " << view;
				expectDraws(scene_, inputs_, results_[b], view, cursor);
			}
		}
	}

	Vector<String> drawErrors(
		ref<const Scene> scene_,
		ref<const CullInputs> inputs_,
		ref<const BatchResult> result_,
		const u32 view_,
		const u32 phase_,
		const u32 pairEnd_,
		const u32 marked_
	) {
		auto errors = Vector<String> {};
		const auto check = [&](const bool holds_, const StringView what_) {
			if (not holds_) {
				errors.emplace_back(std::format("view {}, phase {}: {}", view_, phase_, what_));
			}
		};

		const auto& range = inputs_.ranges[view_];
		const auto& slotCounts = phase_ == 0u ? result_.slotCounts : result_.secondSlotCounts;
		const auto& allCommands = phase_ == 0u ? result_.commands : result_.secondCommands;
		const auto& drawCounts = phase_ == 0u ? result_.drawCounts : result_.secondDrawCounts;
		const auto& start = result_.phases[view_][phase_];
		const auto& end = result_.phases[view_][phase_ + 1u];

		check(start.pairs <= pairEnd_ && end.pairs == pairEnd_, "the pairs end elsewhere");
		if (not errors.empty()) {
			return errors;
		}

		const auto pairs = std::span { result_.pairs }.subspan(range.first + start.pairs, pairEnd_ - start.pairs);

		auto firsts = Vector<u32> {};
		auto total = 0u;
		for (const auto count : std::span { slotCounts }.subspan(range.countFirst, range.slotCount)) {
			firsts.push_back(range.first + start.records + total);
			total += count;
		}

		for (auto i = 0u; i < range.drawBinCount; ++i) {
			const auto& bin = inputs_.drawBins[range.drawBinFirst + i];
			auto commands = Vector<DrawCommand> {};
			for (auto slot = bin.first; slot < bin.first + bin.capacity; ++slot) {
				const auto local = slot - range.slotFirst;
				const auto count = slotCounts[range.countFirst + local];
				if (count != 0u) {
					const auto& section = scene_.tables.sections[scene_.tables.drawSlots[slot].section];
					commands.emplace_back(
						section.indexCount, count, section.firstIndex, section.vertexOffset, firsts[local]
					);
				}
			}

			const auto listed = std::span { allCommands }
				.subspan(range.countFirst + bin.first - range.slotFirst, commands.size());
			check(std::ranges::equal(listed, commands), std::format("commands of bin {}", bin.bin));

			auto at = range.drawCountFirst + bin.countFirst - inputs_.drawBins[range.drawBinFirst].countFirst;
			for (auto before = 0uLL; before < bin.capacity; before += inputs_.drawCountLimit) {
				const auto left = commands.size() - std::min<u64>(before, commands.size());
				check(
					drawCounts[at] == std::min<u64>(left, inputs_.drawCountLimit),
					std::format("draw counts of bin {}", bin.bin)
				);
				++at;
			}
		}

		for (const auto& pair : pairs) {
			if (pair.slot == markedSlot) {
				continue;
			}

			if (pair.slot < range.slotFirst || pair.slot >= range.slotFirst + range.slotCount) {
				check(false, "a pair has a slot outside the view");
				continue;
			}

			const auto at = firsts[pair.slot - range.slotFirst] + pair.rank;
			const auto expected = DrawRecord {
				.instance = pair.instance,
				.section = scene_.tables.drawSlots[pair.slot].section,
				.itemBase = pair.itemBase
			};
			check(at < result_.records.size() && result_.records[at] == expected, "a record differs from its pair");
		}

		check(end.records == start.records + total, "record count");
		check(end.marked == marked_, "marked pairs");
		check(end.faults == 0u, "the slot counts do not add up");
		return errors;
	}

	void expectDraws(
		ref<const Scene> scene_,
		ref<const CullInputs> inputs_,
		ref<const BatchResult> result_,
		const u32 view_,
		ref<const DrawCursor> cursor_
	) {
		const auto pairEnd = std::min(cursor_.pairs, inputs_.ranges[view_].capacity);
		for (const auto& error : drawErrors(scene_, inputs_, result_, view_, 0u, pairEnd, cursor_.marked)) {
			ADD_FAILURE() << error;
		}
	}

	DrawTest secondPhase(ref<const Scene> scene_, ref<CullInputs> inputs_) {
		auto test = DrawTest { .view = static_cast<u32>(inputs_.views.size()) - 1u };
		// not a whole number of scatter groups, so the last one reaches the stale pairs
		for (const auto& pair : expectedPairs(scene_, inputs_.views[test.view]) | std::views::take(37)) {
			test.second.emplace_back(pair.instance, static_cast<u32>(test.second.size()), pair.slot);
		}

		const auto room = static_cast<u32>(test.second.size()) + stalePairs;
		inputs_.ranges[test.view].capacity += room;
		inputs_.pairCapacity += room;
		return test;
	}

	CullCounters expectedCounters(ref<const Scene> scene_, ref<const ViewRecord> view_) {
		// by `Reject`, up to eNone
		constexpr auto fields = std::array {
			&CullCounters::flags, &CullCounters::flags, &CullCounters::flags,
			&CullCounters::layers, &CullCounters::layers, &CullCounters::distance,
			&CullCounters::volume, &CullCounters::volume, &CullCounters::size
		};

		static_assert(fields.size() == static_cast<std::size_t>(Reject::eNone));

		auto counters = CullCounters {};
		for (auto slot = 0u; slot < slotCount; ++slot) {
			const auto reason = static_cast<std::size_t>(judge(scene_.tables, slot, view_).reason);
			if (reason < fields.size()) {
				++(counters.*fields[reason]);
			}
		}

		return counters;
	}

	void expectEveryReason(ref<const Scene> scene_, const u32 viewCount_) {
		auto reasons = std::array<u32, rejectCount> {};
		for (auto v = 0u; v < viewCount_; ++v) {
			const auto view = makeSceneView(v);
			for (auto slot = 0u; slot < slotCount; ++slot) {
				++reasons[static_cast<std::size_t>(judge(scene_.tables, slot, view).reason)];
			}
		}

		for (auto i = 0uz; i < rejectCount; ++i) {
			EXPECT_GT(reasons[i], 0u) << "reason " << i << " with " << viewCount_ << " views";
		}
	}
}
