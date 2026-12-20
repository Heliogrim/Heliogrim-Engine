#include "pch.h"

/**/

#include "SpinUntil.hpp"
#include "TestCompScheduler.hpp"

import Engine.Async;
import Engine.Common;
import Engine.Logging;
import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;

namespace SchedulerModule {
	TEST(WorkerSlot, DenseAndStablePerThread) {
		structuredRuntimeTest(
			4u,
			[](nmpt<engine::Scheduler> s_) {
				constexpr auto workerCount = 4u;
				constexpr auto taskCount = 512u;

				auto mtx = concurrent::SpinMutex {};
				auto seen = Vector<std::pair<thread::thread_id, u32>> {};

				/**
				 * Rendezvous: a spinning task holds its worker, so the first records come from distinct workers.
				 */
				auto rendezvous = JoinCounter { workerCount };
				for (auto i = 0u; i < workerCount; ++i) {
					s_->exec(
						task::make_task(
							[&] {
								withLock(mtx, [&] { seen.push_back({ thread::self::getId(), thread::self::workerSlot() }); });
								::hg::test::spinUntil([&] { return withLock(mtx, [&] { return seen.size() >= workerCount; }); });
								rendezvous.done();
							}
						)
					);
				}
				rendezvous.wait();

				auto slots = DenseSet<u32> {};
				auto ids = DenseSet<thread::thread_id> {};
				for (const auto& [id, slot] : seen) {
					slots.insert(slot);
					ids.insert(id);
				}
				EXPECT_EQ(seen.size(), workerCount);
				EXPECT_EQ(slots.size(), workerCount);
				EXPECT_EQ(ids.size(), workerCount);
				for (auto slot = 0u; slot < workerCount; ++slot) {
					EXPECT_TRUE(slots.contains(slot));
				}

				/**
				 * Stability: every observation of a thread maps to the same slot and vice versa.
				 */
				auto counter = JoinCounter { taskCount };
				for (auto i = 0u; i < taskCount; ++i) {
					s_->exec(
						task::make_task(
							[&] {
								const auto id = thread::self::getId();
								const auto slot = thread::self::workerSlot();
								withLock(mtx, [&] { seen.push_back({ id, slot }); });
								counter.done();
							}
						)
					);
				}
				counter.wait();

				auto slotOfThread = DenseMap<thread::thread_id, u32> {};
				auto threadOfSlot = DenseMap<u32, thread::thread_id> {};
				for (const auto& [id, slot] : seen) {
					EXPECT_LT(slot, workerCount);
					EXPECT_EQ(slotOfThread.try_emplace(id, slot).first->second, slot);
					EXPECT_EQ(threadOfSlot.try_emplace(slot, id).first->second, id);
				}

				EXPECT_EQ(thread::self::workerSlot(), thread::noWorkerSlot);
			}
		);
	}

	class SchedulerStop :
		public ::testing::Test {
	protected:
		void SetUp() override { Logger::setup(); }

		void TearDown() override { Logger::destroy(); }
	};

	TEST_F(SchedulerStop, ReportsStoppingAroundLifetime) {
		auto scheduler = engine::TestCompScheduler {};
		EXPECT_TRUE(scheduler.isStopping());

		scheduler.setup(2u, 0u, engine::scheduler::LanePolicyConfig {});
		EXPECT_FALSE(scheduler.isStopping());

		scheduler.destroy();
		EXPECT_TRUE(scheduler.isStopping());
	}

	TEST_F(SchedulerStop, StressQueryDuringLifetime) {
		constexpr auto cycles = 200u;
		constexpr auto batch = 16u;

		for (auto cycle = 0u; cycle < cycles; ++cycle) {
			auto scheduler = engine::TestCompScheduler {};
			scheduler.setup(4u, 0u, engine::scheduler::LanePolicyConfig {});
			EXPECT_FALSE(scheduler.isStopping());

			auto ran = std::atomic<u32> { 0u };
			auto sawStopping = std::atomic<u32> { 0u };
			auto counter = JoinCounter { batch };
			for (auto i = 0u; i < batch; ++i) {
				scheduler.exec(
					task::make_task(
						[&] {
							if (scheduler.isStopping()) {
								sawStopping.fetch_add(1u, std::memory_order::relaxed);
							}
							ran.fetch_add(1u, std::memory_order::relaxed);
							counter.done();
						}
					)
				);
			}
			counter.wait();

			EXPECT_EQ(ran.load(), batch);
			EXPECT_EQ(sawStopping.load(), 0u);

			scheduler.destroy();
			EXPECT_TRUE(scheduler.isStopping());
		}
	}

	TEST_F(SchedulerStop, TaskObservesStopDuringDestroy) {
		auto scheduler = engine::TestCompScheduler {};
		scheduler.setup(2u, 0u, engine::scheduler::LanePolicyConfig {});

		auto entered = std::atomic<bool> { false };
		auto observed = std::atomic<bool> { false };
		scheduler.exec(
			task::make_task(
				[&] {
					entered.store(true, std::memory_order::release);
					observed.store(::hg::test::spinUntil([&] { return scheduler.isStopping(); }), std::memory_order::release);
				}
			)
		);

		ASSERT_TRUE(::hg::test::spinUntil([&] { return entered.load(std::memory_order::acquire); }));

		scheduler.destroy();
		EXPECT_TRUE(observed.load(std::memory_order::acquire));
	}
}
