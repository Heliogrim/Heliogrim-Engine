#include "pch.h"

/**/

#include "../Engine.Physics.Jolt/FiberJobSystem.hpp"
#include "../Engine.Scheduler.Test/SpinUntil.hpp"
#include "../Engine.Scheduler.Test/TestCompScheduler.hpp"

/**/

import Engine.Common;
import Engine.Logging;
import Engine.Physics.Jolt;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg::engine::scheduler;

namespace hg::test {
	namespace {
		const auto jobColor = JPH::Color::sGrey;
		constexpr auto spinWindow = std::chrono::microseconds { 50 };

		void spinFor(const std::chrono::microseconds window_) {
			const auto until = std::chrono::steady_clock::now() + window_;
			while (std::chrono::steady_clock::now() < until) {
				std::this_thread::yield();
			}
		}

		/** Adds 256 counting jobs to a fresh barrier; the caller waits and destroys it. */
		[[nodiscard]] ptr<JPH::JobSystem::Barrier> queueCountingBatch(
			ref<FiberJobSystem> jobSystem_,
			ref<std::atomic<u32>> counter_
		) {
			auto* const barrier = jobSystem_.CreateBarrier();
			for (auto i = 0u; i < 256u; ++i) {
				barrier->AddJob(
					jobSystem_.CreateJob("count", jobColor, [&counter_] { counter_.fetch_add(1u); })
				);
			}
			return barrier;
		}

		/**
		 * Waits on a helper thread so a lost wake-up fails the test instead of hanging it.
		 * On timeout the helper stays parked and cannot be joined, so the process ends at once after reporting.
		 */
		void waitBounded(ref<FiberJobSystem> jobSystem_, ptr<JPH::JobSystem::Barrier> barrier_) {
			auto returned = std::atomic<bool> { false };
			auto waiter = std::thread {
				[&] {
					jobSystem_.WaitForJobs(barrier_);
					returned.store(true);
				}
			};

			if (not spinUntil([&] { return returned.load(); })) {
				ADD_FAILURE() << "WaitForJobs did not return within the bound.";
				std::fflush(stdout);
				std::quick_exit(1);
			}

			waiter.join();
		}
	}

	class FiberJobSystemTest :
		public ::testing::Test {
	protected:
		void SetUp() override {
			_backend.setup();
		}

		void TearDown() override {
			_backend.destroy();
		}

	private:
		PhysicsBackend _backend;
	};

	TEST_F(FiberJobSystemTest, BarrierCompletesFromPlainThread) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto counter = std::atomic<u32> { 0u };

				auto* const barrier = queueCountingBatch(jobSystem, counter);
				waitBounded(jobSystem, barrier);
				jobSystem.DestroyBarrier(barrier);

				EXPECT_EQ(counter.load(), 256u);
			}
		);
	}

	TEST_F(FiberJobSystemTest, BarrierCompletesFromFiber) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto counter = std::atomic<u32> { 0u };
				auto finished = std::atomic<bool> { false };

				scheduler_->exec(
					task::make_task(
						[&] {
							auto* const barrier = queueCountingBatch(jobSystem, counter);
							jobSystem.WaitForJobs(barrier);
							jobSystem.DestroyBarrier(barrier);
							finished.store(true);
						}
					)
				);

				ASSERT_TRUE(spinUntil([&] { return finished.load(); }));
				EXPECT_EQ(counter.load(), 256u);
			}
		);
	}

	TEST_F(FiberJobSystemTest, BarrierIsReusable) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto counter = std::atomic<u32> { 0u };
				auto* const barrier = jobSystem.CreateBarrier();

				for (auto phase = 1u; phase <= 2u; ++phase) {
					for (auto i = 0u; i < 32u; ++i) {
						barrier->AddJob(jobSystem.CreateJob("phase", jobColor, [&counter] { counter.fetch_add(1u); }));
					}
					waitBounded(jobSystem, barrier);
					EXPECT_EQ(counter.load(), phase * 32u);
				}

				jobSystem.DestroyBarrier(barrier);
			}
		);
	}

	TEST_F(FiberJobSystemTest, NestedJobCreation) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto counter = std::atomic<u32> { 0u };
				auto* const barrier = jobSystem.CreateBarrier();

				barrier->AddJob(
					jobSystem.CreateJob(
						"parent",
						jobColor,
						[&] {
							counter.fetch_add(1u);
							for (auto i = 0u; i < 4u; ++i) {
								barrier->AddJob(jobSystem.CreateJob("child", jobColor, [&] { counter.fetch_add(1u); }));
							}
						}
					)
				);
				waitBounded(jobSystem, barrier);

				EXPECT_EQ(counter.load(), 5u);
				jobSystem.DestroyBarrier(barrier);
			}
		);
	}

	TEST_F(FiberJobSystemTest, DependenciesRunAfter) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto stamp = std::atomic<u32> { 0u };
				auto parentsDone = std::atomic<u32> { 0u };
				auto parentsSeenByChild = std::atomic<u32> { 0u };
				auto* const barrier = jobSystem.CreateBarrier();

				auto child = jobSystem.CreateJob(
					"child",
					jobColor,
					[&] { parentsSeenByChild.store(parentsDone.load()); },
					2u
				);
				barrier->AddJob(child);

				for (auto i = 0u; i < 2u; ++i) {
					barrier->AddJob(
						jobSystem.CreateJob(
							"parent",
							jobColor,
							[&, child] {
								spinFor(spinWindow);
								stamp.fetch_add(1u);
								parentsDone.fetch_add(1u);
								child.RemoveDependency();
							}
						)
					);
				}
				waitBounded(jobSystem, barrier);

				EXPECT_EQ(parentsSeenByChild.load(), 2u);
				EXPECT_EQ(stamp.load(), 2u);
				jobSystem.DestroyBarrier(barrier);
			}
		);
	}

	TEST_F(FiberJobSystemTest, AlreadyFinishedJobAddsCleanly) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto ran = std::atomic<bool> { false };
				auto* const barrier = jobSystem.CreateBarrier();

				auto handle = jobSystem.CreateJob("early", jobColor, [&] { ran.store(true); });
				ASSERT_TRUE(spinUntil([&] { return handle.IsDone(); }));

				barrier->AddJob(handle);

				auto returned = std::atomic<bool> { false };
				scheduler_->exec(
					task::make_task(
						[&] {
							jobSystem.WaitForJobs(barrier);
							returned.store(true);
						}
					)
				);

				EXPECT_TRUE(spinUntil([&] { return returned.load(); }));
				EXPECT_TRUE(ran.load());
				if (returned.load()) {
					jobSystem.DestroyBarrier(barrier);
				}
			}
		);
	}

	TEST_F(FiberJobSystemTest, MaxConcurrencyIsWidth) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 3u };
				EXPECT_EQ(jobSystem.GetMaxConcurrency(), 3);
			}
		);
	}

	TEST_F(FiberJobSystemTest, InFlightNeverExceedsWidth) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 3u };
				auto go = std::atomic<bool> { false };
				auto running = std::atomic<u32> { 0u };
				auto peakInBody = std::atomic<u32> { 0u };
				auto* const barrier = jobSystem.CreateBarrier();

				for (auto i = 0u; i < 200u; ++i) {
					barrier->AddJob(
						jobSystem.CreateJob(
							"gate",
							jobColor,
							[&] {
								const auto now = running.fetch_add(1u) + 1u;
								auto seen = peakInBody.load();
								while (seen < now && not peakInBody.compare_exchange_weak(seen, now)) {}

								/* Holds every started body until the test released all of them, so the overlap is certain. */
								std::ignore = spinUntil([&] { return go.load(); });
								running.fetch_sub(1u);
							}
						)
					);
				}

				const auto overlapped = spinUntil([&] { return running.load() == 3u; });
				go.store(true);
				waitBounded(jobSystem, barrier);
				jobSystem.DestroyBarrier(barrier);

				EXPECT_TRUE(overlapped);
				EXPECT_EQ(peakInBody.load(), 3u);
				EXPECT_EQ(jobSystem.peakInFlight(), 3u);
			}
		);
	}

	TEST_F(FiberJobSystemTest, DestroyRightAfterWaitDoesNotPanic) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto counter = std::atomic<u32> { 0u };

				for (auto phase = 0u; phase < 200u; ++phase) {
					auto jobSystem = FiberJobSystem { *scheduler_, 4u };
					auto* const barrier = jobSystem.CreateBarrier();
					for (auto i = 0u; i < 64u; ++i) {
						barrier->AddJob(jobSystem.CreateJob("quick", jobColor, [&] { counter.fetch_add(1u); }));
					}

					waitBounded(jobSystem, barrier);
					jobSystem.DestroyBarrier(barrier);
					/* The job system is destroyed at once, while the last jobs may still run their cap-slot tail. */
				}

				EXPECT_EQ(counter.load(), 200u * 64u);
			}
		);
	}

	TEST_F(FiberJobSystemTest, ReadyListDrainsAtWidthOne) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 1u };
				auto counter = std::atomic<u32> { 0u };
				auto* const barrier = jobSystem.CreateBarrier();

				for (auto i = 0u; i < 64u; ++i) {
					barrier->AddJob(jobSystem.CreateJob("serial", jobColor, [&] { counter.fetch_add(1u); }));
				}

				auto returned = std::atomic<bool> { false };
				scheduler_->exec(
					task::make_task(
						[&] {
							jobSystem.WaitForJobs(barrier);
							returned.store(true);
						}
					)
				);

				/* A parked wait would hang forever on a regression; the bound turns that into a failure. */
				const auto drained = spinUntil([&] { return returned.load(); });
				EXPECT_TRUE(drained);
				EXPECT_EQ(counter.load(), 64u);
				if (drained) {
					jobSystem.DestroyBarrier(barrier);
				} else {
					std::quick_exit(1);
				}
			}
		);
	}

	TEST_F(FiberJobSystemTest, DestroyWithJobsPendingPanics) {
		GTEST_FLAG_SET(death_test_style, "threadsafe");

		EXPECT_DEATH(
			SchedulerModule::structuredRuntimeTest(
				2u,
				[](nmpt<engine::Scheduler> scheduler_) {
					auto jobSystem = FiberJobSystem { *scheduler_, 1u };
					auto release = std::atomic<bool> { false };
					auto started = std::atomic<bool> { false };

					auto handle = jobSystem.CreateJob(
						"blocked",
						jobColor,
						[&] {
							started.store(true);
							std::ignore = spinUntil([&] { return release.load(); });
						}
					);
					std::ignore = spinUntil([&] { return started.load(); });
				}
			),
			"destroyed while jobs are queued, ready or running"
		);
	}

	TEST_F(FiberJobSystemTest, WaitAfterStoppingPanics) {
		GTEST_FLAG_SET(death_test_style, "threadsafe");

		EXPECT_DEATH(
			([] {
				Logger::setup();
				auto scheduler = engine::TestCompScheduler {};
				scheduler.setup(2u, 0u, LanePolicyConfig {});
				auto jobSystem = FiberJobSystem { scheduler, 1u };
				auto* const barrier = jobSystem.CreateBarrier();
				scheduler.destroy();
				jobSystem.WaitForJobs(barrier);
			}()),
			"WaitForJobs after the scheduler began stopping"
		);
	}

	TEST_F(FiberJobSystemTest, NonPowerOfTwoPoolPanics) {
		GTEST_FLAG_SET(death_test_style, "threadsafe");

		EXPECT_DEATH(
			([] {
				Logger::setup();
				auto scheduler = engine::TestCompScheduler {};
				scheduler.setup(2u, 0u, LanePolicyConfig {});
				auto jobSystem = FiberJobSystem { scheduler, 1u, 100u };
			}()),
			"maxJobs must be a power of two"
		);
	}
}
