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

		constexpr auto stressWidth = 3u;
		constexpr auto stressParents = 4u;
		constexpr auto stressChildren = 2u;
		constexpr auto stressRounds = 150u;

		struct StressShared {
			std::atomic<u32> running { 0u };
			std::atomic<u32> peakInBody { 0u };
			std::atomic<u32> badRounds { 0u };
			std::atomic<u32> finished { 0u };
		};

		struct StressContext {
			std::array<std::atomic<u32>, stressParents * (1u + stressChildren)> ran {};
		};

		void enterBody(ref<StressShared> shared_) {
			const auto now = shared_.running.fetch_add(1u) + 1u;
			auto seen = shared_.peakInBody.load();
			while (seen < now && not shared_.peakInBody.compare_exchange_weak(seen, now)) {}
			std::this_thread::yield();
		}

		/** One queuing context: parents queue their children from the body, one barrier, reused for every round. */
		void runStressContext(ref<FiberJobSystem> jobSystem_, ref<StressContext> context_, ref<StressShared> shared_) {
			auto* const barrier = jobSystem_.CreateBarrier();
			for (auto round = 0u; round < stressRounds; ++round) {
				for (auto p = 0u; p < stressParents; ++p) {
					barrier->AddJob(
						jobSystem_.CreateJob(
							"parent",
							jobColor,
							[&, p, barrier] {
								enterBody(shared_);
								context_.ran[p].fetch_add(1u);
								for (auto c = 0u; c < stressChildren; ++c) {
									barrier->AddJob(
										jobSystem_.CreateJob(
											"child",
											jobColor,
											[&, p, c] {
												enterBody(shared_);
												context_.ran[stressParents + p * stressChildren + c].fetch_add(1u);
												shared_.running.fetch_sub(1u);
											}
										)
									);
								}
								shared_.running.fetch_sub(1u);
							}
						)
					);
				}

				jobSystem_.WaitForJobs(barrier);

				auto exact = true;
				for (auto& ran : context_.ran) {
					exact = ran.exchange(0u) == 1u && exact;
				}
				if (not exact) {
					shared_.badRounds.fetch_add(1u);
				}
			}

			jobSystem_.DestroyBarrier(barrier);
			shared_.finished.fetch_add(1u);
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

	TEST_F(FiberJobSystemTest, StressCapUnderNestedQueueing) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, stressWidth };
				auto shared = StressShared {};
				auto contexts = std::array<StressContext, 4u> {};

				/* Two plain threads and two fibers queue at once; every parent queues children from its own body. */
				auto helpers = std::array<std::thread, 2u> {};
				for (auto i = 0u; i < helpers.size(); ++i) {
					helpers[i] = std::thread { [&, i] { runStressContext(jobSystem, contexts[i], shared); } };
				}
				for (auto i = 2u; i < contexts.size(); ++i) {
					scheduler_->exec(task::make_task([&, i] { runStressContext(jobSystem, contexts[i], shared); }));
				}

				if (not spinUntil([&] { return shared.finished.load() == contexts.size(); }, std::chrono::seconds { 20 })) {
					ADD_FAILURE() << "Stress contexts did not finish within the bound.";
					std::fflush(stdout);
					std::quick_exit(1);
				}

				for (auto& helper : helpers) {
					helper.join();
				}

				EXPECT_EQ(shared.badRounds.load(), 0u);
				EXPECT_LE(shared.peakInBody.load(), stressWidth);
				EXPECT_LE(jobSystem.peakInFlight(), stressWidth);

				/* The destructor waits unbounded for _inFlight == 0 and would hang forever on broken accounting. */
				if (HasFailure()) {
					std::fflush(stdout);
					std::quick_exit(1);
				}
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
