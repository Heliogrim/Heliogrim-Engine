#include "pch.h"

/**/

#ifdef WIN32
#include <Engine.Common/stdafx.h>
/**/
#include <processthreadsapi.h>
#endif

import Engine.Common;
import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler::thread;
using namespace hg;

namespace hg::test {
	namespace {
		CacheTopology topologyOf(const std::initializer_list<u32> sizes_) {
			CacheTopology topology {};
			for (const auto size : sizes_) {
				topology.groups.emplace_back(Vector<u32>(size));
			}
			return topology;
		}

		#ifdef WIN32
		void addRecord(
			ref<Vector<std::byte>> records_,
			const u32 id_,
			const u8 cache_,
			const u16 group_ = 0u,
			const u32 extra_ = 0u,
			const CPU_SET_INFORMATION_TYPE type_ = CpuSetInformation
		) {
			SYSTEM_CPU_SET_INFORMATION record {};
			record.Size = sizeof(record) + extra_;
			record.Type = type_;
			record.CpuSet.Id = id_;
			record.CpuSet.Group = group_;
			record.CpuSet.LastLevelCacheIndex = cache_;

			const auto offset = records_.size();
			records_.resize(offset + record.Size);
			std::memcpy(records_.data() + offset, &record, sizeof(record));
		}

		Vector<Vector<u32>> parsed(ref<const Vector<std::byte>> records_) {
			return CacheTopology::fromCpuSets({ records_.data(), records_.size() }).groups;
		}
		#endif
	}

	#ifdef WIN32
	TEST(CacheTopology, GroupsByLastLevelCache) {
		Vector<std::byte> records {};
		addRecord(records, 256u, 0u);
		// longer than the struct and odd, so the records behind it are unaligned
		addRecord(records, 257u, 0u, 0u, 3u);
		addRecord(records, 258u, 1u);
		addRecord(records, 259u, 1u);

		EXPECT_EQ(parsed(records), (Vector<Vector<u32>> { { 256u, 257u }, { 258u, 259u } }));
	}

	TEST(CacheTopology, SameIndexInTwoProcessorGroupsIsTwoCaches) {
		Vector<std::byte> records {};
		addRecord(records, 256u, 0u, 0u);
		addRecord(records, 320u, 0u, 1u);

		EXPECT_EQ(parsed(records), (Vector<Vector<u32>> { { 256u }, { 320u } }));
	}

	TEST(CacheTopology, SkipsOtherRecordTypes) {
		Vector<std::byte> records {};
		addRecord(records, 256u, 0u);
		addRecord(records, 257u, 1u, 0u, 0u, static_cast<CPU_SET_INFORMATION_TYPE>(1));
		addRecord(records, 258u, 0u);

		EXPECT_EQ(parsed(records), (Vector<Vector<u32>> { { 256u, 258u } }));
	}

	TEST(CacheTopology, LargestGroupIsFirst) {
		Vector<std::byte> records {};
		addRecord(records, 256u, 0u);
		addRecord(records, 257u, 1u);
		addRecord(records, 258u, 1u);

		EXPECT_EQ(parsed(records), (Vector<Vector<u32>> { { 257u, 258u }, { 256u } }));
	}

	TEST(CacheTopology, StopsAtABrokenRecord) {
		Vector<std::byte> records {};
		addRecord(records, 256u, 0u);
		const auto whole = records.size();
		addRecord(records, 257u, 0u);
		const auto expected = Vector<Vector<u32>> { { 256u } };

		// runs past the end
		records.resize(records.size() - 1uz);
		EXPECT_EQ(parsed(records), expected);

		// size 0
		std::ranges::fill(records.begin() + whole, records.end(), std::byte {});
		EXPECT_EQ(parsed(records), expected);
	}

	TEST(CacheTopology, QueryListsEachCpuSetOnce) {
		Vector<u32> ids {};
		for (const auto& group : CacheTopology::query().groups) {
			ids.append_range(group);
		}

		ASSERT_FALSE(ids.empty());
		std::ranges::sort(ids);
		EXPECT_EQ(std::ranges::adjacent_find(ids), ids.end());
	}

	TEST(CacheTopology, SetCpuSetsAppliesValidIdsOnly) {
		const auto groups = CacheTopology::query().groups;
		ASSERT_FALSE(groups.empty());
		const auto& ids = groups.front();

		std::atomic_bool release { false };
		Vector<u32> selected(1024uz);
		Thread thread {};
		ASSERT_TRUE(
			thread.start(
				[&](void*) { // NOLINT(void-pointer): the signature of Thread::start
					release.wait(false);
					ULONG count = 0uL;
					(void)::GetThreadSelectedCpuSets(
						::GetCurrentThread(),
						reinterpret_cast<PULONG>(selected.data()),
						static_cast<ULONG>(selected.size()),
						&count
					);
					selected.resize(count);
				},
				nullptr
			)
		);

		EXPECT_TRUE(thread.setCpuSets({ ids.data(), ids.size() }));
		const u32 invalid = ~0u;
		EXPECT_FALSE(thread.setCpuSets({ &invalid, 1uz }));

		release.store(true);
		release.notify_one();
		EXPECT_TRUE(thread.join());
		EXPECT_EQ(selected, ids);
	}
	#endif

	TEST(CacheTopology, AwayWorkers) {
		EXPECT_EQ(topologyOf({ 12u, 12u }).awayWorkers(20u, 4u), 10u);
		EXPECT_EQ(topologyOf({ 12u, 12u }).awayWorkers(8u, 4u), 4u);
		EXPECT_EQ(topologyOf({ 12u, 12u }).awayWorkers(7u, 4u), 0u);
		EXPECT_EQ(topologyOf({ 12u, 12u }).awayWorkers(6u, 3u), 3u);
		EXPECT_EQ(topologyOf({ 16u, 8u }).awayWorkers(12u, 4u), 4u);
		EXPECT_EQ(topologyOf({ 22u, 2u }).awayWorkers(20u, 4u), 0u);
		EXPECT_EQ(topologyOf({ 24u }).awayWorkers(20u, 4u), 0u);
		EXPECT_EQ(topologyOf({ 8u, 8u, 8u }).awayWorkers(20u, 4u), 0u);
		EXPECT_EQ(topologyOf({}).awayWorkers(20u, 4u), 0u);
		EXPECT_EQ(topologyOf({ 0u, 0u }).awayWorkers(20u, 4u), 0u);
		EXPECT_EQ(topologyOf({ 24u, 0u }).awayWorkers(20u, 4u), 0u);
	}
}
