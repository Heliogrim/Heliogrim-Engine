#include "pch.h"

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
}

/**/

namespace {
	Tables::Tables(ref<const GpuSceneBudget> budget_) :
		queue(make_smr<RetireQueue>()),
		tables(queue, {}, budget_) {}

	void Tables::take() {
		auto uploads = tables.takeUploads();
		for (auto i = 0uz; i < sceneTableCount; ++i) {
			const auto& upload = uploads[i];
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
		tables.accept(std::move(uploads));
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
}
