#include "pch.h"

/**/

#include "RetireFrames.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;

namespace {
	constexpr auto coveredMask = 0x1FFu;

	/** Neighbouring refs records of one region. */
	struct BlankRun {
		u32 first;
		u32 count;
	};

	struct Tables {
	public:
		explicit Tables(ref<const GpuSceneBudget> budget_ = {});

	public:
		Arc<RetireQueue> queue;
		GpuSceneTables tables;
		std::array<u64, sceneTableCount> sizes {};
		std::array<Vector<u8>, sceneTableCount> bytes {};

	public:
		void take();

		/** Takes and accepts, the result is a copy of the accepted uploads. */
		SceneUploads draw();

		template <typename Record_>
		[[nodiscard]] Record_ at(const SceneTable table_, const u32 index_) const {
			auto record = Record_ {};
			const auto& table = bytes[static_cast<u32>(table_)];
			const auto offset = index_ * sizeof(Record_);
			EXPECT_LE(offset + sizeof(Record_), table.size());
			if (offset + sizeof(Record_) <= table.size()) {
				std::memcpy(&record, table.data() + offset, sizeof(Record_));
			}
			return record;
		}

		template <typename Record_>
		[[nodiscard]] u64 records(const SceneTable table_) const {
			return sizes[static_cast<u32>(table_)] / sizeof(Record_);
		}

		[[nodiscard]] SceneCounts counts() const {
			return at<SceneCounts>(SceneTable::eSceneCounts, 0u);
		}

		[[nodiscard]] InstanceBlock block(const u32 index_) const {
			return at<InstanceBlock>(SceneTable::eInstanceBlocks, index_);
		}

		[[nodiscard]] InstanceRefs refs(const InstanceId id_) const {
			return at<InstanceRefs>(SceneTable::eInstanceRefs, id_.index);
		}

		[[nodiscard]] u32 escaped(const u32 position_) const {
			return at<u32>(SceneTable::eEscapedInstances, position_);
		}

		[[nodiscard]] u32 outOfBounds() const;
	};

	[[nodiscard]] InstanceId dynamic(ref<GpuSceneTables> tables_);

	[[nodiscard]] Vector<InstanceId> dynamics(ref<GpuSceneTables> tables_, const u32 count_);

	[[nodiscard]] InstanceTransform placed(const f32 x_);

	void put(
		ref<GpuSceneTables> tables_,
		const InstanceId id_,
		const f32 x_,
		const InstanceMotion motion_ = InstanceMotion::eContinuous
	);

	[[nodiscard]] u64 spawnsIn(ref<const SceneUploads> uploads_);

	[[nodiscard]] bool sendsRefs(ref<const SceneUploads> uploads_, const InstanceId id_);

	[[nodiscard]] ptr<const ScatterEntry> entryOf(ref<const SceneUploads> uploads_, const InstanceId id_);

	/** A held-back batch: nothing but the empty refs records of `runs_`. */
	void expectBlankRefs(ref<const SceneUploads> uploads_, std::initializer_list<BlankRun> runs_);

	constexpr auto savePrevious = static_cast<u32>(ScatterFlag::eSavePrevious);
	constexpr auto discontinuity = static_cast<u32>(ScatterFlag::eDiscontinuity);
	constexpr auto smallBudget = GpuSceneBudget { .initialInstances = 256u, .maximumInstances = 4096u };
	constexpr auto starvedBudget =
		GpuSceneBudget { .initialInstances = 256u, .maximumInstances = 4096u, .uploadBytesPerFrame = 1uLL };
}

namespace hg::test {
	TEST(GpuSceneTablesHost, DynamicAndStaticBlockRecords) {
		auto t = Tables {};
		static_cast<void>(dynamic(t.tables));

		auto ids = Vector<InstanceId>(40uz);
		const auto centres = Vector<math::fvec3>(40uz);
		ASSERT_TRUE(t.tables.allocateGroup(math::ivec3 { 1, 2, 3 }, true, centres, ids).has_value());
		t.take();

		EXPECT_EQ(t.block(0u).flags, static_cast<u32>(BlockFlag::eNoBlockCull));
		const auto group = t.block(1u);
		EXPECT_EQ(group.cell, (math::ivec3 { 1, 2, 3 }));
		EXPECT_EQ(group.first, 256u);
		EXPECT_EQ(group.count & coveredMask, 40u);
		EXPECT_EQ(group.flags, static_cast<u32>(BlockFlag::eStatic));
	}

	TEST(GpuSceneTablesHost, FreeingTheHighestMemberShrinksTheBlockCount) {
		auto t = Tables {};
		auto ids = Vector<InstanceId>(3uz);
		const auto centres = Vector<math::fvec3>(3uz);
		ASSERT_TRUE(t.tables.allocateGroup({}, true, centres, ids).has_value());
		std::ranges::sort(ids, {}, &InstanceId::index);
		t.take();
		EXPECT_EQ(t.block(0u).count & coveredMask, 3u);

		t.tables.free(ids[2]);
		t.take();
		EXPECT_EQ(t.block(0u).count & coveredMask, 2u);
		EXPECT_EQ(t.counts().instanceCount, 2u);
	}

	TEST(GpuSceneTablesHost, FreeingAnEscapedEntryMovesTheLastOne) {
		auto t = Tables {};
		const auto a = dynamic(t.tables);
		const auto b = dynamic(t.tables);
		const auto c = dynamic(t.tables);
		t.tables.markEscaped(a);
		t.tables.markEscaped(b);
		t.tables.markEscaped(c);
		t.tables.markEscaped(a);

		t.tables.free(a);
		t.take();
		EXPECT_EQ(t.counts().escapedCount, 2u);
		EXPECT_EQ(t.escaped(0u), c.index);
		EXPECT_EQ(t.escaped(1u), b.index);

		t.tables.free(c);
		t.take();
		EXPECT_EQ(t.counts().escapedCount, 1u);
		EXPECT_EQ(t.escaped(0u), b.index);
	}

	TEST(GpuSceneTablesHost, WriteKeepsTheEscapedFlag) {
		auto t = Tables {};
		const auto id = dynamic(t.tables);
		t.tables.markEscaped(id);
		t.tables.write(id, {}, InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) });
		t.take();

		EXPECT_EQ(
			t.refs(id).flags,
			static_cast<u32>(InstanceFlag::eVisible) | static_cast<u32>(InstanceFlag::eEscaped)
		);
	}

	TEST(GpuSceneTablesHost, ReusedSlotStartsUnescapedWithClearedRefs) {
		auto t = Tables {};
		const auto first = dynamic(t.tables);
		t.tables.write(first, {}, InstanceRefs { .materialBase = 7u, .layerMask = 6u });
		t.tables.markEscaped(first);
		t.take();

		t.tables.free(first);
		for (auto i = 0u; i < 4u; ++i) {
			t.queue->extract([] { return 1uLL; }, 1uLL);
		}

		const auto second = dynamic(t.tables);
		ASSERT_EQ(second.index, first.index);
		t.take();
		EXPECT_EQ(t.refs(second).materialBase, 0u);
		EXPECT_EQ(t.refs(second).flags, 0u);
		EXPECT_EQ(t.refs(second).layerMask, defaultLayerMask);
		EXPECT_EQ(t.counts().escapedCount, 0u);

		t.tables.markEscaped(second);
		t.take();
		EXPECT_EQ(t.counts().escapedCount, 1u);
		EXPECT_EQ(t.escaped(0u), second.index);
	}

	TEST(GpuSceneTablesHost, FreeGroupKeepsEscapedMembers) {
		auto t = Tables {};
		auto ids = Vector<InstanceId>(3uz);
		const auto centres = Vector<math::fvec3>(3uz);
		const auto group = t.tables.allocateGroup({}, true, centres, ids);
		ASSERT_TRUE(group.has_value());
		std::ranges::sort(ids, {}, &InstanceId::index);
		t.tables.markEscaped(ids[1]);

		t.tables.freeGroup(*group);
		t.take();
		EXPECT_EQ(t.counts().instanceCount, 1u);
		EXPECT_EQ(t.counts().blockCount, 1u);
		EXPECT_EQ(t.block(0u).count & coveredMask, 2u);
		EXPECT_EQ(t.escaped(0u), ids[1].index);

		t.tables.free(ids[1]);
		t.take();
		EXPECT_EQ(t.counts().instanceCount, 0u);
		EXPECT_EQ(t.counts().blockCount, 0u);
		EXPECT_EQ(t.block(0u).count & coveredMask, 0u);
	}

	TEST(GpuSceneTablesHostDeathTest, StaleIdIsIgnored) {
		auto t = Tables {};
		const auto stale = dynamic(t.tables);
		t.tables.free(stale);
#if defined(NDEBUG)
		t.tables.free(stale);
		t.tables.markEscaped(stale);
		t.tables.freeGroup(GroupId {});
		t.tables.write(stale, {}, InstanceRefs { .materialBase = 7u });
		t.take();
		EXPECT_EQ(t.counts().instanceCount, 0u);
		EXPECT_EQ(t.refs(stale).materialBase, 0u);
#else
		EXPECT_DEATH(t.tables.free(stale), "");
		EXPECT_DEATH(t.tables.markEscaped(stale), "");
		EXPECT_DEATH(t.tables.freeGroup(GroupId {}), "");
		EXPECT_DEATH(t.tables.write(stale, {}, {}), "");
#endif
	}

	TEST(GpuSceneTablesHostDeathTest, SecondFreeOfAGroupAsserts) {
		auto t = Tables {};
		auto ids = Vector<InstanceId>(1uz);
		const auto centres = Vector<math::fvec3>(1uz);
		const auto freed = t.tables.allocateGroup({}, true, centres, ids);
		ASSERT_TRUE(freed.has_value());
		t.tables.freeGroup(*freed);
#if defined(NDEBUG)
		t.tables.freeGroup(*freed);
		t.take();
		EXPECT_EQ(t.counts().instanceCount, 0u);
#else
		EXPECT_DEATH(t.tables.freeGroup(*freed), "");
#endif
	}

	TEST(GpuSceneTablesHost, CullClassOutsideTheRangeIsRejected) {
		Logger::setup();

		{
			auto t = Tables {};
			EXPECT_FALSE(t.tables.setCullClass(0u, {}));
			EXPECT_FALSE(t.tables.setCullClass(256u, {}));
		}

		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, MaximumReturnsNone) {
		Logger::setup();

		{
			auto t = Tables { { .maximumInstances = 256u } };
			for (auto i = 0u; i < 256u; ++i) {
				static_cast<void>(dynamic(t.tables));
			}
			EXPECT_FALSE(t.tables.allocateDynamic().has_value());

			auto ids = Vector<InstanceId>(1uz);
			const auto centres = Vector<math::fvec3>(1uz);
			EXPECT_FALSE(t.tables.allocateGroup({}, true, centres, ids).has_value());
		}

		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, RefusedAllocationIsCounted) {
		Logger::setup();

		{
			auto t = Tables { { .maximumInstances = 256u } };
			const auto ids = dynamics(t.tables, 256u);
			EXPECT_EQ(t.tables.stats().refused, 0u);

			EXPECT_FALSE(t.tables.allocateDynamic().has_value());
			EXPECT_EQ(t.tables.stats().refused, 1u);

			auto members = Vector<InstanceId>(1uz);
			const auto centres = Vector<math::fvec3>(1uz);
			EXPECT_FALSE(t.tables.allocateGroup({}, true, centres, members).has_value());
			EXPECT_EQ(t.tables.stats().refused, 2u);

			t.tables.free(ids.front());
			hg::test::frames(*t.queue, 4u);
			EXPECT_TRUE(t.tables.allocateDynamic().has_value());
			EXPECT_EQ(t.tables.stats().refused, 2u);
		}

		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, ConcurrentTakesStayInsideTheTables) {
		constexpr auto threads = 4u;
		constexpr auto rounds = 200u;

		// No growth slack, so a count ahead of its table shows.
		auto t = Tables { { .initialInstances = 1u, .growthFactor = 1.F } };
		auto done = std::atomic<u32> { 0u };
		auto violations = 0u;

		{
			auto writers = Vector<std::jthread> {};
			for (auto i = 0u; i < threads; ++i) {
				writers.emplace_back(
					[&] {
						for (auto round = 0u; round < rounds; ++round) {
							auto ids = Vector<InstanceId>(1uz);
							const auto centres = Vector<math::fvec3>(1uz);
							const auto group = t.tables.allocateGroup({}, true, centres, ids);
							const auto single = t.tables.allocateDynamic();
							if (round % 2u == 0u && group.has_value() && single.has_value()) {
								t.tables.freeGroup(*group);
								t.tables.free(*single);
							}
						}
						done.fetch_add(1u);
					}
				);
			}

			while (done.load() < threads) {
				t.take();
				violations += t.outOfBounds();
			}
		}

		t.take();
		violations += t.outOfBounds();
		EXPECT_EQ(violations, 0u);
		EXPECT_EQ(t.counts().instanceCount, threads * rounds);
	}

	TEST(GpuSceneTablesHost, MoveCarriesSavePrevious) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		const auto first = t.draw();

		put(t.tables, id, 2.F);
		const auto second = t.draw();
		ASSERT_EQ(second.moves.size(), 1uz);
		EXPECT_EQ(second.moves[0].dst, id.index);
		EXPECT_EQ(second.moves[0].flags, savePrevious);
		EXPECT_EQ(second.moves[0].transform, std::bit_cast<InstanceTransformWords>(placed(2.F)));
		EXPECT_GT(second.serial, first.serial);
		ASSERT_EQ(second.entries.regions.size(), 1uz);
		EXPECT_EQ(second.entries.regions[0].dstOffset, 0uz);
		EXPECT_EQ(second.entries.regions[0].size, sizeof(ScatterEntry));
		EXPECT_TRUE(second.entries.bytes.empty());
	}

	TEST(GpuSceneTablesHost, TwoUpdatesBeforeOneDrawGiveOneEntry) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		t.draw();

		put(t.tables, id, 2.F);
		put(t.tables, id, 3.F);
		const auto uploads = t.draw();
		ASSERT_EQ(uploads.moves.size(), 1uz);
		EXPECT_EQ(uploads.moves[0].transform, std::bit_cast<InstanceTransformWords>(placed(3.F)));
	}

	TEST(GpuSceneTablesHost, EveryStampingTakeHasItsOwnSerial) {
		auto t = Tables { smallBudget };
		auto other = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		const auto otherId = dynamic(other.tables);

		put(t.tables, id, 1.F);
		const auto first = t.draw();
		EXPECT_EQ(t.tables.lastDrawnSerial(), first.serial);
		put(t.tables, id, 2.F);
		const auto second = t.draw();
		put(other.tables, otherId, 1.F);
		const auto third = other.draw();

		EXPECT_GT(first.serial, 0u);
		EXPECT_GT(second.serial, first.serial);
		EXPECT_GT(third.serial, second.serial);
	}

	TEST(GpuSceneTablesHost, TakeBeforeTheFirstWriteKeepsTheSpawn) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		t.draw();

		put(t.tables, id, 1.F);
		const auto uploads = t.draw();
		ASSERT_EQ(uploads.moves.size(), 1uz);
		EXPECT_EQ(uploads.moves[0].flags, discontinuity);
	}

	TEST(GpuSceneTablesHost, TeleportToTheSamePlaceIsUsedUp) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		t.draw();

		put(t.tables, id, 1.F, InstanceMotion::eDiscontinuous);
		const auto teleport = t.draw();
		ASSERT_EQ(teleport.moves.size(), 1uz);
		EXPECT_EQ(teleport.moves[0].flags, discontinuity);

		put(t.tables, id, 2.F);
		const auto move = t.draw();
		ASSERT_EQ(move.moves.size(), 1uz);
		EXPECT_EQ(move.moves[0].flags, savePrevious);
	}

	TEST(GpuSceneTablesHost, RedrawnUpdateHasNoEntries) {
		auto t = Tables { smallBudget };
		put(t.tables, dynamic(t.tables), 1.F);
		t.draw();
		const auto serial = t.tables.lastDrawnSerial();

		const auto uploads = t.draw();
		EXPECT_TRUE(uploads.moves.empty());
		EXPECT_TRUE(uploads.entries.regions.empty());
		for (const auto& table : uploads.tables) {
			EXPECT_TRUE(table.regions.empty());
		}
		EXPECT_EQ(uploads.serial, serial);
		EXPECT_EQ(t.tables.lastDrawnSerial(), serial);
	}

	TEST(GpuSceneTablesHost, SpawnAndTeleportAreDiscontinuities) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		const auto spawn = t.draw();
		ASSERT_EQ(spawn.moves.size(), 1uz);
		EXPECT_EQ(spawn.moves[0].flags, discontinuity);

		put(t.tables, id, 2.F, InstanceMotion::eDiscontinuous);
		put(t.tables, id, 3.F);
		const auto teleport = t.draw();
		ASSERT_EQ(teleport.moves.size(), 1uz);
		EXPECT_EQ(teleport.moves[0].flags, discontinuity);
	}

	TEST(GpuSceneTablesHost, ReusedSlotWithEqualTransformIsASpawn) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		t.draw();

		t.tables.free(id);
		t.draw();
		hg::test::frames(*t.queue, 4u);

		const auto reused = dynamic(t.tables);
		ASSERT_EQ(reused.index, id.index);
		put(t.tables, reused, 1.F);
		const auto spawn = t.draw();
		ASSERT_EQ(spawn.moves.size(), 1uz);
		EXPECT_EQ(spawn.moves[0].flags, discontinuity);

		put(t.tables, reused, 2.F);
		const auto move = t.draw();
		ASSERT_EQ(move.moves.size(), 1uz);
		EXPECT_EQ(move.moves[0].flags, savePrevious);
	}

	TEST(GpuSceneTablesHost, RequeueKeepsFlags) {
		auto t = Tables { smallBudget };
		const auto moved = dynamic(t.tables);
		put(t.tables, moved, 1.F);
		t.draw();
		const auto serial = t.tables.lastDrawnSerial();

		const auto single = dynamic(t.tables);
		std::ignore = dynamic(t.tables);
		const auto run = dynamics(t.tables, 64u);
		put(t.tables, moved, 2.F);
		put(t.tables, single, 3.F);
		for (const auto id : run) {
			put(t.tables, id, 4.F);
		}

		auto first = t.tables.takeUploads();
		const auto expected = first;
		t.tables.requeue(std::move(first));
		EXPECT_EQ(t.tables.lastDrawnSerial(), serial);

		const auto repeated = t.draw();
		ASSERT_EQ(repeated.moves.size(), expected.moves.size());
		for (auto i = 0uz; i < expected.moves.size(); ++i) {
			EXPECT_EQ(repeated.moves[i].dst, expected.moves[i].dst);
			EXPECT_EQ(repeated.moves[i].flags, expected.moves[i].flags);
			EXPECT_EQ(repeated.moves[i].transform, expected.moves[i].transform);
		}
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			// Stamps carry the serial of their take.
			const auto& table = repeated.tables[i];
			ASSERT_EQ(table.regions.size(), expected.tables[i].regions.size());
			for (auto k = 0uz; k < table.regions.size(); ++k) {
				EXPECT_EQ(table.regions[k].dstOffset, expected.tables[i].regions[k].dstOffset);
				EXPECT_EQ(table.regions[k].size, expected.tables[i].regions[k].size);
			}
			if (i != static_cast<u32>(SceneTable::eInstanceStamps)) {
				EXPECT_EQ(table.bytes, expected.tables[i].bytes);
			}
		}
	}

	TEST(GpuSceneTablesHost, ThrowingAllocationGivesTheSceneTakeBack) {
		auto t = Tables { smallBudget };
		const auto moved = dynamic(t.tables);
		put(t.tables, moved, 1.F);
		// keeps the teleport a move entry, a run with the spawns would be copied instead
		std::ignore = dynamic(t.tables);
		t.draw();

		put(t.tables, moved, 2.F, InstanceMotion::eDiscontinuous);
		// past the first buffers, so the take has to allocate
		const auto spawned = dynamics(t.tables, 300u);
		for (const auto id : spawned) {
			put(t.tables, id, 3.F);
		}
		const auto allocate = [](const u64, ref<const TableShape>) -> Opt<Buffer> { throw std::runtime_error { "no memory" }; };
		EXPECT_THROW(std::ignore = t.tables.takeUploads(allocate), std::runtime_error);

		const auto uploads = t.draw();
		EXPECT_FALSE(uploads.tables[static_cast<u32>(SceneTable::eInstanceBlocks)].regions.empty());
		EXPECT_FALSE(uploads.tables[static_cast<u32>(SceneTable::eSceneCounts)].regions.empty());
		EXPECT_EQ(spawnsIn(uploads), spawned.size() + 1uz);
		ASSERT_NE(entryOf(uploads, moved), nullptr);
		EXPECT_EQ(entryOf(uploads, moved)->flags, discontinuity);
		for (const auto id : spawned) {
			EXPECT_TRUE(sendsRefs(uploads, id));
		}
	}

	TEST(GpuSceneTablesHost, LongSpawnRunIsCopiedToBothTables) {
		auto t = Tables { smallBudget };
		for (const auto id : dynamics(t.tables, 64u)) {
			put(t.tables, id, 1.F);
		}
		const auto uploads = t.draw();
		EXPECT_TRUE(uploads.moves.empty());

		const auto& transforms = uploads.tables[static_cast<u32>(SceneTable::eInstanceTransform)];
		const auto& previous = uploads.tables[static_cast<u32>(SceneTable::eInstancePrevious)];
		const auto& stamps = uploads.tables[static_cast<u32>(SceneTable::eInstanceStamps)];
		ASSERT_EQ(transforms.regions.size(), 1uz);
		ASSERT_EQ(previous.regions.size(), 1uz);
		EXPECT_EQ(transforms.regions[0].size, 64uz * sizeof(InstanceTransform));
		EXPECT_EQ(previous.regions[0].size, 64uz * sizeof(InstanceTransform));
		EXPECT_EQ(transforms.bytes, previous.bytes);

		ASSERT_EQ(stamps.bytes.size(), 64uz * sizeof(u32));
		for (auto i = 0uz; i < 64uz; ++i) {
			auto stamp = u32 { 0u };
			std::memcpy(&stamp, stamps.bytes.data() + i * sizeof(u32), sizeof(u32));
			EXPECT_EQ(stamp, uploads.serial);
		}

		auto shorter = Tables { smallBudget };
		for (const auto id : dynamics(shorter.tables, 63u)) {
			put(shorter.tables, id, 1.F);
		}
		EXPECT_EQ(shorter.draw().moves.size(), 63uz);
	}

	TEST(GpuSceneTablesHost, BudgetDefersSpawnsWithTheirRefs) {
		auto budget = smallBudget;
		budget.uploadBytesPerFrame = 300uLL * 164uLL + 5uLL * sizeof(ScatterEntry);
		auto t = Tables { budget };
		const auto drawn = dynamics(t.tables, 5u);
		for (const auto id : drawn) {
			put(t.tables, id, 1.F);
		}
		t.draw();

		const auto spawned = dynamics(t.tables, 700u);
		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}

		auto sent = 0uz;
		auto x = 2.F;
		for (const auto expected : { 300uLL, 300uLL, 100uLL }) {
			for (const auto id : drawn) {
				put(t.tables, id, x);
			}
			x += 1.F;

			const auto uploads = t.draw();
			EXPECT_EQ(uploads.moves.size(), 5uz);
			EXPECT_EQ(spawnsIn(uploads), expected);
			sent += expected;
			for (auto i = sent; i < spawned.size(); ++i) {
				EXPECT_FALSE(sendsRefs(uploads, spawned[i]));
			}
		}
	}

	TEST(GpuSceneTablesHost, BudgetFloorIsOneBlock) {
		auto t = Tables { starvedBudget };
		for (const auto id : dynamics(t.tables, 600u)) {
			put(t.tables, id, 1.F);
		}

		for (const auto expected : { 256uLL, 256uLL, 88uLL }) {
			EXPECT_EQ(spawnsIn(t.draw()), expected);
		}
	}

	TEST(GpuSceneTablesHost, TeleportOfADrawnInstanceIsNotDeferred) {
		auto t = Tables { starvedBudget };
		const auto spawned = dynamics(t.tables, 600u);
		const auto drawn = dynamic(t.tables);
		put(t.tables, drawn, 1.F);
		t.draw();

		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}
		put(t.tables, drawn, 2.F, InstanceMotion::eDiscontinuous);

		const auto uploads = t.draw();
		ASSERT_NE(entryOf(uploads, drawn), nullptr);
		EXPECT_EQ(entryOf(uploads, drawn)->flags, discontinuity);
	}

	TEST(GpuSceneTablesHost, RemovalIsNotHiddenByADeferredReuse) {
		auto t = Tables { starvedBudget };
		const auto spawned = dynamics(t.tables, 600u);
		const auto drawn = dynamic(t.tables);
		put(t.tables, drawn, 1.F);
		t.draw();

		t.tables.free(drawn);
		hg::test::frames(*t.queue, 4u);
		const auto reused = dynamic(t.tables);
		ASSERT_EQ(reused.index, drawn.index);
		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}
		put(t.tables, reused, 2.F);

		EXPECT_TRUE(sendsRefs(t.draw(), reused));
	}

	TEST(GpuSceneTablesHost, TeleportThenFreeIsNotDeferred) {
		auto t = Tables { starvedBudget };
		const auto spawned = dynamics(t.tables, 600u);
		const auto drawn = dynamic(t.tables);
		put(t.tables, drawn, 1.F);
		t.draw();

		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}
		put(t.tables, drawn, 2.F, InstanceMotion::eDiscontinuous);
		t.tables.free(drawn);

		const auto uploads = t.draw();
		EXPECT_TRUE(sendsRefs(uploads, drawn));
		EXPECT_NE(entryOf(uploads, drawn), nullptr);
	}

	TEST(GpuSceneTablesHost, SkippedTakesKeepTheUploadBudget) {
		Logger::setup();
		auto t = Tables { starvedBudget };
		// The removed slot sits above the deferred spawns.
		const auto placeholders = dynamics(t.tables, 300u);
		const auto removed = dynamic(t.tables);
		put(t.tables, removed, 1.F);
		for (const auto id : placeholders) {
			t.tables.free(id);
		}
		t.draw();
		hg::test::frames(*t.queue, 4u);

		const auto spawned = dynamics(t.tables, 600u);
		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}
		t.tables.free(removed);

		for (auto i = 0u; i < 3u; ++i) {
			t.tables.accept(
				t.tables.takeUploads([](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; })
			);
		}

		const auto uploads = t.draw();
		EXPECT_EQ(spawnsIn(uploads), 256uLL);
		EXPECT_TRUE(sendsRefs(uploads, removed));
		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, HeldBackBatchBlanksRemovedInstances) {
		Logger::setup();
		auto t = Tables { smallBudget };
		const auto ids = dynamics(t.tables, 8u);
		for (const auto id : ids) {
			put(t.tables, id, 1.F);
		}
		t.draw();

		// spawns past the first buffers, they never reach the GPU
		for (const auto id : dynamics(t.tables, 300u)) {
			put(t.tables, id, 1.F);
		}
		t.tables.free(ids[1]);
		t.tables.free(ids[2]);
		t.tables.free(ids[4]);

		const auto runs = { BlankRun { ids[1].index, 2u }, BlankRun { ids[4].index, 1u } };
		const auto fail = [](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; };

		auto skipped = t.tables.takeUploads(fail);
		expectBlankRefs(skipped, runs);
		t.tables.withhold(skipped);
		expectBlankRefs(skipped, runs);
		t.tables.requeue(std::move(skipped));

		auto repeated = t.tables.takeUploads(fail);
		expectBlankRefs(repeated, runs);
		t.tables.accept(std::move(repeated));

		const auto uploads = t.draw();
		for (const auto id : { ids[1], ids[2], ids[4] }) {
			EXPECT_TRUE(sendsRefs(uploads, id));
		}
		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, WithheldBatchBlanksReusedAndChangedSlots) {
		auto t = Tables { smallBudget };
		const auto ids = dynamics(t.tables, 3u);
		for (const auto id : ids) {
			put(t.tables, id, 1.F);
		}
		t.draw();

		t.tables.free(ids[0]);
		hg::test::frames(*t.queue, 4u);
		const auto reused = dynamic(t.tables);
		ASSERT_EQ(reused.index, ids[0].index);
		put(t.tables, reused, 2.F);
		const auto changed = InstanceRefs { .materialBase = 7u, .flags = static_cast<u32>(InstanceFlag::eVisible) };
		t.tables.write(ids[2], placed(1.F), changed, InstanceMotion::eContinuous);

		const auto runs = { BlankRun { reused.index, 1u }, BlankRun { ids[2].index, 1u } };
		auto withheld = t.tables.takeUploads();
		t.tables.withhold(withheld);
		expectBlankRefs(withheld, runs);
		t.tables.withhold(withheld);
		expectBlankRefs(withheld, runs);
		t.tables.accept(std::move(withheld));

		t.take();
		EXPECT_EQ(t.refs(ids[2]).materialBase, 7u);
		EXPECT_EQ(t.refs(reused).flags, static_cast<u32>(InstanceFlag::eVisible));
	}

	TEST(GpuSceneTablesHost, WithheldBatchBlanksARequeuedSpawn) {
		auto t = Tables { smallBudget };
		const auto id = dynamic(t.tables);
		put(t.tables, id, 1.F);
		t.tables.requeue(t.tables.takeUploads());

		auto withheld = t.tables.takeUploads();
		t.tables.withhold(withheld);
		expectBlankRefs(withheld, { BlankRun { id.index, 1u } });
		t.tables.accept(std::move(withheld));
	}

	TEST(GpuSceneTablesHost, FailedEntryGrowthSkipsTheTake) {
		Logger::setup();
		auto t = Tables { smallBudget };
		const auto ids = dynamics(t.tables, 1100u);
		for (const auto id : ids) {
			put(t.tables, id, 1.F);
		}
		const auto before = t.draw();

		for (const auto id : ids) {
			put(t.tables, id, 2.F);
		}
		t.tables.free(ids[5]);
		auto skipped = t.tables.takeUploads(
			[](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; }
		);
		expectBlankRefs(skipped, { BlankRun { ids[5].index, 1u } });
		EXPECT_EQ(skipped.entries.size, before.entries.size);
		t.tables.accept(std::move(skipped));

		const auto uploads = t.draw();
		EXPECT_GT(uploads.entries.size, before.entries.size);
		ASSERT_EQ(uploads.moves.size(), ids.size());
		EXPECT_EQ(uploads.moves.front().flags, savePrevious);
		Logger::destroy();
	}

	TEST(GpuSceneTablesHost, FailedGrowthSkipsTheTakeAndKeepsChanges) {
		Logger::setup();
		auto t = Tables { smallBudget };
		const auto drawn = dynamic(t.tables);
		const auto removed = dynamic(t.tables);
		put(t.tables, drawn, 1.F);
		put(t.tables, removed, 1.F);
		const auto before = t.draw();
		const auto serial = t.tables.lastDrawnSerial();

		auto spawned = dynamics(t.tables, 300u);
		// One block each, so the block table grows too.
		for (auto i = 0u; i < 10u; ++i) {
			auto member = std::array<InstanceId, 1uz> {};
			const auto centre = std::array<math::fvec3, 1uz> {};
			ASSERT_TRUE(t.tables.allocateGroup({}, true, centre, member).has_value());
			spawned.push_back(member[0]);
		}
		for (const auto id : spawned) {
			put(t.tables, id, 1.F);
		}
		put(t.tables, drawn, 2.F, InstanceMotion::eDiscontinuous);
		t.tables.free(removed);

		// only the removed instance is blanked on the GPU, everything else waits
		const auto expectHeld = [&](ref<const SceneUploads> uploads_) {
			expectBlankRefs(uploads_, { BlankRun { removed.index, 1u } });
			EXPECT_EQ(uploads_.serial, serial);
		};

		auto skipped = t.tables.takeUploads(
			[](const u64, ref<const TableShape>) -> Opt<Buffer> { return None; }
		);
		expectHeld(skipped);
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			EXPECT_TRUE(skipped.tables[i].skipped);
			EXPECT_EQ(skipped.tables[i].size, before.tables[i].size);
			EXPECT_EQ(skipped.tables[i].generation, before.tables[i].generation);
		}
		t.tables.accept(std::move(skipped));
		EXPECT_EQ(t.tables.lastDrawnSerial(), serial);

		// The tables grown before and after the failing one describe their copy and fill.
		constexpr auto transforms = static_cast<u32>(SceneTable::eInstanceTransform);
		constexpr auto refs = static_cast<u32>(SceneTable::eInstanceRefs);
		constexpr auto blocks = static_cast<u32>(SceneTable::eInstanceBlocks);
		const auto failRefs = [](const u64, ref<const TableShape> shape_) -> Opt<Buffer> {
			if (shape_.name == "instance refs") {
				return None;
			}

			return SomeVal<Buffer>();
		};
		const auto expectGrown = [&](ref<const SceneUploads> uploads_) {
			expectHeld(uploads_);
			for (const auto i : { transforms, blocks }) {
				const auto& table = uploads_.tables[i];
				EXPECT_GT(table.size, before.tables[i].size);
				EXPECT_EQ(table.copySize, before.tables[i].size);
				EXPECT_EQ(table.fillSize, table.size - before.tables[i].size);
			}
			EXPECT_EQ(uploads_.tables[refs].size, before.tables[refs].size);
		};

		auto requeued = t.tables.takeUploads(failRefs);
		expectGrown(requeued);
		t.tables.requeue(std::move(requeued));

		auto partial = t.tables.takeUploads(failRefs);
		expectGrown(partial);
		t.tables.accept(std::move(partial));

		const auto uploads = t.draw();
		EXPECT_EQ(uploads.tables[transforms].fillSize, 0uLL);
		EXPECT_GT(uploads.tables[refs].size, before.tables[refs].size);
		EXPECT_NE(uploads.serial, serial);
		EXPECT_EQ(spawnsIn(uploads), spawned.size() + 1uz);
		ASSERT_NE(entryOf(uploads, drawn), nullptr);
		EXPECT_EQ(entryOf(uploads, drawn)->flags, discontinuity);
		EXPECT_TRUE(sendsRefs(uploads, removed));
		for (const auto id : spawned) {
			EXPECT_TRUE(sendsRefs(uploads, id));
		}
		Logger::destroy();
	}
}

/**/

namespace {
	Tables::Tables(ref<const GpuSceneBudget> budget_) :
		queue(make_smr<RetireQueue>()),
		tables(queue, {}, budget_) {}

	void Tables::take() {
		const auto uploads = draw();
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			const auto& upload = uploads.tables[i];
			EXPECT_FALSE(static_cast<bool>(upload.buffer));
			sizes[i] = upload.size;
			bytes[i].resize(upload.size);

			auto source = 0uz;
			for (const auto& region : upload.regions) {
				EXPECT_LE(region.dstOffset + region.size, upload.size);
				if (region.dstOffset + region.size <= upload.size) {
					std::memcpy(bytes[i].data() + region.dstOffset, upload.bytes.data() + source, region.size);
				}
				source += region.size;
			}
		}

		auto& transforms = bytes[static_cast<u32>(SceneTable::eInstanceTransform)];
		for (const auto& move : uploads.moves) {
			const auto offset = move.dst * sizeof(InstanceTransform);
			EXPECT_LE(offset + sizeof(InstanceTransform), transforms.size());
			if (offset + sizeof(InstanceTransform) <= transforms.size()) {
				std::memcpy(transforms.data() + offset, move.transform.data(), sizeof(InstanceTransform));
			}
		}
	}

	SceneUploads Tables::draw() {
		auto uploads = tables.takeUploads();
		auto copy = uploads;
		tables.accept(std::move(uploads));
		return copy;
	}

	u32 Tables::outOfBounds() const {
		const auto published = counts();
		const auto instances = records<InstanceTransform>(SceneTable::eInstanceTransform);
		const auto refRecords = records<InstanceRefs>(SceneTable::eInstanceRefs);
		const auto blocks = records<InstanceBlock>(SceneTable::eInstanceBlocks);

		auto result = 0u;
		result += published.instanceHighWater > instances ? 1u : 0u;
		result += published.instanceHighWater > refRecords ? 1u : 0u;
		result += published.blockHighWater > blocks ? 1u : 0u;
		for (auto i = 0u; i < blocks; ++i) {
			const auto record = block(i);
			result += record.first + (record.count & coveredMask) > instances ? 1u : 0u;
		}
		return result;
	}

	InstanceId dynamic(ref<GpuSceneTables> tables_) {
		const auto id = tables_.allocateDynamic();
		EXPECT_TRUE(id.has_value());
		return id.value_or(InstanceId {});
	}

	Vector<InstanceId> dynamics(ref<GpuSceneTables> tables_, const u32 count_) {
		auto ids = Vector<InstanceId> {};
		for (auto i = 0u; i < count_; ++i) {
			ids.push_back(dynamic(tables_));
		}
		return ids;
	}

	InstanceTransform placed(const f32 x_) {
		return InstanceTransform { .row0 = { 1.F, 0.F, 0.F, x_ } };
	}

	void put(ref<GpuSceneTables> tables_, const InstanceId id_, const f32 x_, const InstanceMotion motion_) {
		tables_.write(id_, placed(x_), InstanceRefs { .flags = static_cast<u32>(InstanceFlag::eVisible) }, motion_);
	}

	u64 spawnsIn(ref<const SceneUploads> uploads_) {
		auto count = 0uLL;
		for (const auto& region : uploads_.tables[static_cast<u32>(SceneTable::eInstancePrevious)].regions) {
			count += region.size / sizeof(InstanceTransform);
		}
		for (const auto& move : uploads_.moves) {
			count += (move.flags & discontinuity) != 0u ? 1u : 0u;
		}
		return count;
	}

	bool sendsRefs(ref<const SceneUploads> uploads_, const InstanceId id_) {
		const auto offset = id_.index * sizeof(InstanceRefs);
		return std::ranges::any_of(
			uploads_.tables[static_cast<u32>(SceneTable::eInstanceRefs)].regions,
			[offset](const auto& region_) {
				return offset >= region_.dstOffset && offset < region_.dstOffset + region_.size;
			}
		);
	}

	ptr<const ScatterEntry> entryOf(ref<const SceneUploads> uploads_, const InstanceId id_) {
		const auto found = std::ranges::find(uploads_.moves, id_.index, &ScatterEntry::dst);
		return found == uploads_.moves.end() ? nullptr : &*found;
	}

	void expectBlankRefs(ref<const SceneUploads> uploads_, std::initializer_list<BlankRun> runs_) {
		ASSERT_EQ(uploads_.tables.size(), sceneTableCount);
		EXPECT_TRUE(uploads_.moves.empty());
		EXPECT_TRUE(uploads_.entries.regions.empty());
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			EXPECT_TRUE(uploads_.tables[i].skipped);
			if (i != static_cast<u32>(SceneTable::eInstanceRefs)) {
				EXPECT_TRUE(uploads_.tables[i].regions.empty());
				EXPECT_TRUE(uploads_.tables[i].bytes.empty());
			}
		}

		const auto& table = uploads_.tables[static_cast<u32>(SceneTable::eInstanceRefs)];
		ASSERT_EQ(table.regions.size(), runs_.size());
		auto count = 0uz;
		auto region = table.regions.begin();
		for (const auto& run : runs_) {
			EXPECT_EQ(region->dstOffset, run.first * sizeof(InstanceRefs));
			EXPECT_EQ(region->size, run.count * sizeof(InstanceRefs));
			++region;
			count += run.count;
		}

		const auto blank = InstanceRefs {};
		ASSERT_EQ(table.bytes.size(), count * sizeof(InstanceRefs));
		for (auto i = 0uz; i < count; ++i) {
			EXPECT_EQ(std::memcmp(table.bytes.data() + i * sizeof(InstanceRefs), &blank, sizeof(InstanceRefs)), 0);
		}
	}
}
