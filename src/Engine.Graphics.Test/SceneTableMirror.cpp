#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg;
using namespace hg::engine::graphics;

namespace {
	struct Record {
		u32 value;
		u32 check;
	};

	constexpr auto stride = sizeof(Record);

	using Mirror = TableMirror<Record>;

	struct Defaulted {
		u32 value = 0xFFFFFFFFu;
		u32 mask = 1u;
	};

	[[nodiscard]] Record make(const u32 value_);

	void replay(ref<const Mirror::Runs> runs_, ref<Vector<Record>> target_);

	[[nodiscard]] Vector<std::pair<u64, u64>> spans(ref<const Mirror::Runs> runs_);
}

namespace hg::test {
	TEST(SceneTableMirror, NeighboursFormOneRun) {
		auto mirror = Mirror {};
		mirror.grow(200u);
		for (const auto index : { 65u, 3u, 63u, 199u, 64u }) {
			mirror.write(index, make(index));
		}

		const auto runs = mirror.takeRuns();
		EXPECT_EQ(spans(runs), (Vector<std::pair<u64, u64>> { { 3u, 1u }, { 63u, 3u }, { 199u, 1u } }));
		EXPECT_EQ(runs.bytes.size(), 5uz * stride);
		EXPECT_TRUE(mirror.takeRuns().regions.empty());
	}

	TEST(SceneTableMirror, BytesFollowRegionOrder) {
		auto mirror = Mirror {};
		mirror.grow(128u);
		mirror.write(100u, make(7u));
		mirror.write(2u, make(9u));

		auto target = Vector<Record>(128uz);
		const auto runs = mirror.takeRuns();
		ASSERT_EQ(runs.bytes.size(), 2uz * stride);
		replay(runs, target);
		EXPECT_EQ(target[2].value, 9u);
		EXPECT_EQ(target[100].value, 7u);
	}

	TEST(SceneTableMirror, EqualWriteMarksNothing) {
		auto mirror = Mirror {};
		mirror.grow(4u);
		mirror.write(1u, Record {});
		EXPECT_TRUE(mirror.takeRuns().regions.empty());

		mirror.write(1u, make(5u));
		static_cast<void>(mirror.takeRuns());
		mirror.write(1u, make(5u));

		const auto runs = mirror.takeRuns();
		EXPECT_TRUE(runs.regions.empty());
		EXPECT_TRUE(runs.bytes.empty());
	}

	TEST(SceneTableMirror, RequeueRestoresTakenRuns) {
		auto mirror = Mirror {};
		mirror.grow(130u);
		for (const auto index : { 1u, 2u, 70u }) {
			mirror.write(index, make(index));
		}
		const auto taken = mirror.takeRuns();

		mirror.requeue(taken);
		const auto again = mirror.takeRuns();
		EXPECT_EQ(spans(again), spans(taken));
		EXPECT_EQ(again.bytes, taken.bytes);

		mirror.write(2u, make(42u));
		mirror.requeue(taken);

		auto target = Vector<Record>(130uz);
		const auto newest = mirror.takeRuns();
		EXPECT_EQ(spans(newest), spans(taken));
		replay(newest, target);
		EXPECT_EQ(target[2].value, 42u);
	}

	TEST(SceneTableMirror, GrowthKeepsContentAndMarksNothing) {
		auto mirror = Mirror {};
		mirror.grow(4u);
		mirror.write(3u, make(11u));
		static_cast<void>(mirror.takeRuns());

		mirror.grow(200u);
		mirror.grow(2u);
		EXPECT_EQ(mirror.size(), 200u);
		EXPECT_EQ(mirror.read(3u).value, 11u);
		EXPECT_EQ(mirror.read(199u).value, 0u);
		EXPECT_TRUE(mirror.takeRuns().regions.empty());
	}

	TEST(SceneTableMirror, FreshRecordsAreZeroBytes) {
		auto mirror = TableMirror<Defaulted> {};
		mirror.grow(4u);
		mirror.write(0u, Defaulted { 0u, 0u });
		EXPECT_TRUE(mirror.takeRuns().regions.empty());

		mirror.write(1u, Defaulted {});
		const auto runs = mirror.takeRuns();
		ASSERT_EQ(runs.regions.size(), 1uz);
		EXPECT_EQ(runs.regions[0].dstOffset, sizeof(Defaulted));
		ASSERT_EQ(runs.bytes.size(), sizeof(Defaulted));
		const auto expected = Defaulted {};
		EXPECT_EQ(std::memcmp(runs.bytes.data(), &expected, sizeof(Defaulted)), 0);
	}

	TEST(SceneTableMirror, GrowthKeepsPendingAndTakenMarks) {
		auto mirror = Mirror {};
		mirror.grow(4u);
		mirror.write(3u, make(11u));
		mirror.grow(200u);

		const auto pending = mirror.takeRuns();
		EXPECT_EQ(spans(pending), (Vector<std::pair<u64, u64>> { { 3u, 1u } }));

		mirror.grow(1000u);
		mirror.requeue(pending);
		const auto again = mirror.takeRuns();
		EXPECT_EQ(spans(again), spans(pending));
		EXPECT_EQ(again.bytes, pending.bytes);
	}

	TEST(SceneTableMirror, ConcurrentWriteAndTake) {
		constexpr auto threadCount = 4u;
		constexpr auto perThread = 16384u;
		constexpr auto count = threadCount * perThread;

		auto mirror = Mirror {};
		mirror.grow(count);

		auto target = Vector<Record>(count);
		auto running = std::atomic<u32> { threadCount };
		auto start = std::latch { threadCount + 1u };
		// Holds the writers half-way until the taker has requeued once.
		auto requeued = std::latch { 1 };

		{
			auto threads = Vector<std::jthread> {};
			for (auto t = 0u; t < threadCount; ++t) {
				threads.emplace_back(
					[&, t]() {
						start.arrive_and_wait();
						for (auto i = 0u; i < perThread; ++i) {
							if (i == perThread / 2u) {
								requeued.wait();
							}

							// Each record is written once, so a dropped run is never repaired.
							const auto index = i * threadCount + t;
							mirror.write(index, make(index + 1u));
						}
						--running;
					}
				);
			}

			start.arrive_and_wait();
			for (auto take = 0u; running.load() != 0u;) {
				const auto runs = mirror.takeRuns();
				if (runs.regions.empty()) {
					std::this_thread::yield();
					continue;
				}

				if (take % 3u == 0u) {
					mirror.requeue(runs);
					if (take == 0u) {
						requeued.count_down();
					}

				} else {
					replay(runs, target);
				}
				++take;
			}
		}

		replay(mirror.takeRuns(), target);

		auto lost = 0u;
		for (auto i = 0u; i < count; ++i) {
			const auto record = mirror.read(i);
			if (target[i].value != record.value || target[i].check != record.check) {
				++lost;
			}
		}
		EXPECT_EQ(lost, 0u);
	}

	TEST(SceneTableMirror, TouchMarksAnUnchangedRecord) {
		auto mirror = Mirror {};
		mirror.grow(4u);
		std::ignore = mirror.takeRuns();

		mirror.touch(2u);
		const auto runs = mirror.takeRuns();
		ASSERT_EQ(runs.regions.size(), 1uz);
		EXPECT_EQ(runs.regions[0].dstOffset, 2uz * sizeof(Record));
		EXPECT_EQ(runs.regions[0].size, sizeof(Record));
	}

	TEST(SceneTableMirror, KeptRecordsStayDirty) {
		auto mirror = Mirror {};
		mirror.grow(4u);
		for (auto i = 0u; i < 4u; ++i) {
			mirror.write(i, Record { i + 1u, i + 1u });
		}

		const auto first = spans(mirror.takeRuns([](const u32 index_) { return index_ == 1u; }));
		ASSERT_EQ(first.size(), 2uz);
		EXPECT_EQ(first[0], (std::pair<u64, u64> { 0uLL, 1uLL }));
		EXPECT_EQ(first[1], (std::pair<u64, u64> { 2uLL, 2uLL }));

		const auto second = spans(mirror.takeRuns());
		ASSERT_EQ(second.size(), 1uz);
		EXPECT_EQ(second[0], (std::pair<u64, u64> { 1uLL, 1uLL }));
	}

	TEST(SceneTableMirrorDeathTest, WritePastSizeAsserts) {
		auto mirror = Mirror {};
		mirror.grow(4u);
#if defined(NDEBUG)
		mirror.write(4u, make(1u));
		static_cast<void>(mirror.read(4u));
		mirror.requeue({ .regions = { BufferRegion { 4u * stride, stride } }, .bytes = {} });
		EXPECT_TRUE(mirror.takeRuns().regions.empty());
#else
		EXPECT_DEATH(mirror.write(4u, make(1u)), "");
		EXPECT_DEATH(static_cast<void>(mirror.read(4u)), "");
		EXPECT_DEATH(mirror.requeue({ .regions = { BufferRegion { 4u * stride, stride } }, .bytes = {} }), "");
#endif
	}
}

/**/

namespace {
	Record make(const u32 value_) {
		return Record { value_, ~value_ };
	}

	void replay(ref<const Mirror::Runs> runs_, ref<Vector<Record>> target_) {
		const auto target = std::as_writable_bytes(std::span { target_ });
		auto source = std::as_bytes(std::span { runs_.bytes });
		for (const auto& region : runs_.regions) {
			std::ranges::copy(source.first(region.size), target.subspan(region.dstOffset, region.size).begin());
			source = source.subspan(region.size);
		}
	}

	Vector<std::pair<u64, u64>> spans(ref<const Mirror::Runs> runs_) {
		auto out = Vector<std::pair<u64, u64>> {};
		for (const auto& region : runs_.regions) {
			out.emplace_back(region.dstOffset / stride, region.size / stride);
		}
		return out;
	}
}
