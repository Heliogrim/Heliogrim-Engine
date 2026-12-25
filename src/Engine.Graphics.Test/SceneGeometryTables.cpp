#include "pch.h"

/**/

#include "RetireFrames.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Logging;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace {
	constexpr auto poolSizes = PoolLimits { .vertexCount = 1000uLL, .indexCount = 1000uLL };

	[[nodiscard]] Opt<GeometryId> tryAdd(
		ref<GeometryTables> tables_,
		std::span<const IndexRange> sections_,
		const u32 vertexOffset_ = 0u,
		ref<const PoolLimits> limits_ = poolSizes
	);

	[[nodiscard]] GeometryId add(ref<GeometryTables> tables_, const u32 sectionCount_ = 1u);

	[[nodiscard]] u32 firstSection(ref<GeometryTables> tables_, const GeometryId id_);
}

namespace hg::test {
	TEST(SceneGeometryTables, EntryHoldsSectionRange) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };
		static_cast<void>(add(tables, 2u));

		const auto sections = std::array { IndexRange { 30u, 6u }, IndexRange { 36u, 964u } };
		const auto id = tables.add(
			{
				.localSphere = math::fvec4 { 1.F, 2.F, 3.F, 4.F },
				.localMin = math::fvec3 { -1.F },
				.localMax = math::fvec3 { 1.F },
				.vertexOffset = 999u,
				.sections = sections
			},
			poolSizes
		);

		ASSERT_TRUE(id.has_value());
		EXPECT_EQ(id->index, 1u);

		const auto entry = tables.entries().read(id->index);
		EXPECT_EQ(entry.header.localSphere.w, 4.F);
		EXPECT_EQ(entry.localMin.x, -1.F);
		EXPECT_EQ(entry.localMax.x, 1.F);
		EXPECT_EQ(entry.kind, GeometryKind::eLegacy);
		EXPECT_EQ(entry.sectionCount, 2u);
		EXPECT_EQ(entry.payload, (std::array { 2u, 999u, 0u, 1u }));

		for (auto i = 0u; i < 2u; ++i) {
			const auto section = tables.sections().read(2u + i);
			EXPECT_EQ(section.firstIndex, sections[i].firstIndex);
			EXPECT_EQ(section.indexCount, sections[i].indexCount);
			EXPECT_EQ(section.vertexOffset, 999);
			EXPECT_EQ(section.flags, 0u);
		}
	}

	TEST(SceneGeometryTables, RejectsRangesOutsideThePoolsAndChangesNothing) {
		Logger::setup();

		{
			auto queue = make_smr<RetireQueue>();
			auto tables = GeometryTables { queue };

			const auto valid = std::array { IndexRange { 0u, 3u } };
			const auto pastIndexPool = std::array { IndexRange { 0u, 3u }, IndexRange { 990u, 11u } };
			const auto overflow = std::array { IndexRange { 0u, 3u }, IndexRange { 0xFFFFFFFFu, 2u } };
			constexpr auto wide = PoolLimits { .vertexCount = 1uLL << 40u, .indexCount = 1uLL << 40u };

			EXPECT_FALSE(tryAdd(tables, pastIndexPool).has_value());
			EXPECT_FALSE(tryAdd(tables, valid, 1000u).has_value());
			EXPECT_FALSE(tryAdd(tables, overflow, 0u, wide).has_value());
			EXPECT_FALSE(tryAdd(tables, valid, 0x80000000u, wide).has_value());
			EXPECT_FALSE(tryAdd(tables, {}).has_value());

			EXPECT_EQ(tables.entries().size(), 0u);
			EXPECT_EQ(tables.sections().size(), 0u);
			EXPECT_EQ(tables.cullClasses().size(), 0u);
			EXPECT_EQ(tables.materialSlots().size(), 0u);

			const auto id = add(tables);
			EXPECT_EQ(id.index, 0u);
			EXPECT_EQ(firstSection(tables, id), 0u);
		}

		Logger::destroy();
	}

	TEST(SceneGeometryTables, FreedIdAndSectionsReturnOnlyAfterTheTagCompletes) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };
		const auto first = add(tables);
		static_cast<void>(add(tables));

		tables.remove(first);
		EXPECT_EQ(tables.entries().read(first.index).sectionCount, 1u);

		queue->extract([] { return 1uLL; }, 0uLL);
		const auto early = add(tables);
		EXPECT_EQ(early.index, 2u);
		EXPECT_EQ(firstSection(tables, early), 2u);

		frames(*queue);
		const auto late = add(tables);
		EXPECT_EQ(late.index, first.index);
		EXPECT_EQ(firstSection(tables, late), 0u);
	}

	TEST(SceneGeometryTables, FreedNeighbourSectionsMergeAndLowestFitWins) {
		// The release order decides whether a range merges with the next or the previous one.
		for (const auto lowestFirst : { false, true }) {
			SCOPED_TRACE(lowestFirst);

			auto queue = make_smr<RetireQueue>();
			auto tables = GeometryTables { queue };
			const auto a = add(tables, 1u);
			const auto b = add(tables, 2u);
			static_cast<void>(add(tables, 1u));

			tables.remove(lowestFirst ? a : b);
			tables.remove(lowestFirst ? b : a);
			frames(*queue);

			// Only the merged range [0, 3) holds three sections.
			const auto merged = add(tables, 3u);
			EXPECT_EQ(merged.index, 0u);
			EXPECT_EQ(firstSection(tables, merged), 0u);
			EXPECT_EQ(tables.sections().size(), 4u);
			EXPECT_EQ(firstSection(tables, add(tables)), 4u);
		}
	}

	TEST(SceneGeometryTables, RetireAfterTheTablesAreGone) {
		auto queue = make_smr<RetireQueue>();

		{
			auto tables = GeometryTables { queue };
			tables.remove(add(tables));
		}

		queue->drain();
		EXPECT_EQ(queue->ran(), queue->deferred());
	}

	TEST(SceneGeometryTables, DefaultCullClassIsZeroAlsoForAReusedId) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };
		const auto id = add(tables);
		EXPECT_EQ(tables.cullClasses().read(0u), 0u);

		EXPECT_TRUE(tables.setCullClass(id, 255u));
		EXPECT_EQ(tables.cullClasses().read(0u), 255u);

		tables.remove(id);
		frames(*queue);
		EXPECT_EQ(add(tables).index, id.index);
		EXPECT_EQ(tables.cullClasses().read(0u), 0u);
	}

	TEST(SceneGeometryTables, CullClassAbove255IsRejected) {
		Logger::setup();

		{
			auto queue = make_smr<RetireQueue>();
			auto tables = GeometryTables { queue };
			const auto id = add(tables);

			EXPECT_FALSE(tables.setCullClass(id, 256u));
			EXPECT_EQ(tables.cullClasses().read(0u), 0u);
		}

		Logger::destroy();
	}

	TEST(SceneGeometryTables, CullClassAtOddIdUploadsOneWordAndKeepsNeighbours) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };
		auto ids = std::array<GeometryId, 6uz> {};
		for (auto& id : ids) {
			id = add(tables);
		}

		EXPECT_TRUE(tables.setCullClass(ids[0], 1u));
		EXPECT_TRUE(tables.setCullClass(ids[2], 3u));
		EXPECT_TRUE(tables.setCullClass(ids[3], 4u));
		static_cast<void>(tables.cullClasses().takeRuns());

		EXPECT_TRUE(tables.setCullClass(ids[5], 6u));
		const auto runs = tables.cullClasses().takeRuns();

		ASSERT_EQ(runs.regions.size(), 1uz);
		EXPECT_EQ(runs.regions[0].dstOffset, 4uLL);
		EXPECT_EQ(runs.regions[0].size, 4uLL);
		EXPECT_EQ(tables.cullClasses().read(1u), 0x00000600u);

		EXPECT_TRUE(tables.setCullClass(ids[1], 2u));
		EXPECT_EQ(tables.cullClasses().read(0u), 0x04030201u);
	}

	TEST(SceneGeometryTables, FallbackMaterialSlotsCoverLargestSectionCount) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };

		static_cast<void>(add(tables, 3u));
		EXPECT_EQ(tables.materialSlots().size(), 3u);
		static_cast<void>(add(tables, 1u));
		EXPECT_EQ(tables.materialSlots().size(), 3u);
		static_cast<void>(add(tables, 5u));
		ASSERT_EQ(tables.materialSlots().size(), 5u);

		for (auto i = 0u; i < 5u; ++i) {
			const auto slot = tables.materialSlots().read(i);
			EXPECT_EQ(slot.classId, 0u);
			EXPECT_EQ(slot.texture, (std::array { 0u, 0u, 0u }));
		}
	}

	TEST(SceneGeometryTables, ConcurrentAddAndRemove) {
		constexpr auto threadCount = 8u;
		constexpr auto rounds = 200u;
		constexpr auto maxSections = 4u;

		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };

		auto idTaken = Vector<std::atomic_bool>(threadCount * rounds);
		auto sectionTaken = Vector<std::atomic_bool>(threadCount * rounds * maxSections);
		auto failures = std::atomic_uint32_t { 0u };
		auto running = std::atomic_uint32_t { threadCount };

		{
			auto start = std::latch { threadCount };
			auto threads = Vector<std::jthread> {};
			for (auto t = 0u; t < threadCount; ++t) {
				threads.emplace_back(
					[&, t] {
						start.arrive_and_wait();

						for (auto round = 0u; round < rounds; ++round) {
							const auto count = 1u + (t + round) % maxSections;
							const auto id = add(tables, count);
							if (id.index >= idTaken.size()) {
								++failures;
								continue;
							}

							const auto first = firstSection(tables, id);
							if (idTaken[id.index].exchange(true) || first + count > sectionTaken.size()) {
								++failures;
								continue;
							}

							for (auto i = first; i < first + count; ++i) {
								failures += sectionTaken[i].exchange(true) ? 1u : 0u;
							}
							// A class of its own: a lost update of the shared word shows in this id's byte.
							failures += tables.setCullClass(id, t + 1u) ? 0u : 1u;
							std::this_thread::yield();
							const auto word = tables.cullClasses().read(id.index / 4u);
							failures += ((word >> ((id.index % 4u) * 8u)) & 0xFFu) == t + 1u ? 0u : 1u;

							idTaken[id.index] = false;
							for (auto i = first; i < first + count; ++i) {
								sectionTaken[i] = false;
							}
							tables.remove(id);
						}
						--running;
					}
				);
			}

			while (running.load() != 0u) {
				frames(*queue, 1u);
				std::this_thread::yield();
			}
		}

		queue->drain();
		EXPECT_EQ(failures.load(), 0u);
		// Longer than all adds together: starts at 0 only if every range merged back into the end.
		EXPECT_EQ(firstSection(tables, add(tables, threadCount * rounds * maxSections)), 0u);
	}

	TEST(SceneGeometryTablesDeathTest, RemoveOfAnIdThatIsNotLiveAsserts) {
		auto queue = make_smr<RetireQueue>();
		auto tables = GeometryTables { queue };
		const auto stale = add(tables);
		tables.remove(stale);

#if defined(NDEBUG)
		// assertd is a no-op: nothing is retired twice.
		tables.remove(stale);
		EXPECT_FALSE(tables.setCullClass(stale, 1u));
		frames(*queue);
		EXPECT_EQ(add(tables).index, 0u);
		EXPECT_EQ(add(tables).index, 1u);
#else
		EXPECT_DEATH(tables.remove(stale), "");
		EXPECT_DEATH(static_cast<void>(tables.setCullClass(stale, 1u)), "");
#endif
	}
}

/**/

namespace {
	Opt<GeometryId> tryAdd(
		ref<GeometryTables> tables_,
		std::span<const IndexRange> sections_,
		const u32 vertexOffset_,
		ref<const PoolLimits> limits_
	) {
		return tables_.add({ .vertexOffset = vertexOffset_, .sections = sections_ }, limits_);
	}

	GeometryId add(ref<GeometryTables> tables_, const u32 sectionCount_) {
		const auto sections = Vector<IndexRange>(sectionCount_, IndexRange { 0u, 3u });
		const auto id = tryAdd(tables_, sections);
		EXPECT_TRUE(id.has_value());
		return id.value_or(GeometryId {});
	}

	u32 firstSection(ref<GeometryTables> tables_, const GeometryId id_) {
		return tables_.entries().read(id_.index).payload[0];
	}
}
