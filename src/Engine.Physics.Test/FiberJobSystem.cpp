#include "pch.h"

/**/

#include <Jolt/Jolt.h>
#include <Jolt/Core/Mutex.h>
#include <Jolt/Physics/Body/BodyLock.h>

/**/

#include "PileScene.hpp"
#include "../Engine.Physics.Jolt/FiberJobSystem.hpp"
#include "../Engine.Physics.Jolt/PhysicsTempAllocator.hpp"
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

		/** Holds a lock on this thread; more waiters than workers can only arrive at it when waiting parks the fiber. */
		void expectWaitersParked(const auto& hold_, const auto& wait_) {

			constexpr auto workers = 2u;
			constexpr auto waiters = 8u;

			SchedulerModule::structuredRuntimeTest(
				workers,
				[&](nmpt<engine::Scheduler> scheduler_) {
					auto arrived = std::atomic<u32> { 0u };
					auto done = std::atomic<u32> { 0u };

					{
						const auto held = hold_();
						for (auto idx = 0u; idx < waiters; ++idx) {
							scheduler_->exec(
								task::make_task(
									[&] {
										arrived.fetch_add(1u);
										{ const auto lock = wait_(); }
										done.fetch_add(1u);
									}
								)
							);
						}

						if (not spinUntil([&] { return arrived.load() == waiters; })) {
							ADD_FAILURE() << "The waiting fibers block every worker.";
							std::fflush(stdout);
							std::quick_exit(1);
						}
						EXPECT_EQ(done.load(), 0u);
					}

					if (not spinUntil([&] { return done.load() == waiters; })) {
						ADD_FAILURE() << "A waiting fiber did not get the lock.";
						std::fflush(stdout);
						std::quick_exit(1);
					}
				}
			);
		}

		/**
		 * Waits on a helper thread so a lost wake-up fails the test instead of hanging it.
		 * On timeout the helper stays parked and cannot be joined, so the process ends at once after reporting.
		 */
		void waitBounded(ref<FiberJobSystem> jobSystem_, const ptr<JPH::JobSystem::Barrier> barrier_) {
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
	private:
		PhysicsBackend _backend;

	protected:
		void SetUp() override {
			_backend.setup();
		}

		void TearDown() override {
			_backend.destroy();
		}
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
								parentsDone.fetch_add(1u);
								child.RemoveDependency();
							}
						)
					);
				}
				waitBounded(jobSystem, barrier);

				EXPECT_EQ(parentsSeenByChild.load(), 2u);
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

	TEST_F(FiberJobSystemTest, ReadyJobKeepsItsCacheGroup) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			[](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 1u };
				auto* const barrier = jobSystem.CreateBarrier();
				auto release = Signal {};
				auto seen = std::atomic<CacheGroup> { CacheGroup::eInherit };
				auto firstQueued = std::atomic<bool> { false };
				auto secondQueued = std::atomic<bool> { false };

				execIn(
					scheduler_,
					CacheGroup::eFirst,
					[&] {
						barrier->AddJob(jobSystem.CreateJob("blocking", jobColor, [&] { release.wait(); }));
						firstQueued.store(true);
					}
				);
				waitOrExit([&] { return firstQueued.load(); });

				execIn(
					scheduler_,
					CacheGroup::eSecond,
					[&] {
						barrier->AddJob(
							jobSystem.CreateJob(
								"ready",
								jobColor,
								[&] { seen.store(resolveCacheGroup(CacheGroup::eInherit)); }
							)
						);
						secondQueued.store(true);
					}
				);
				waitOrExit([&] { return secondQueued.load(); });

				// the finishing first job submits the second one
				release.set();
				waitBounded(jobSystem, barrier);
				jobSystem.DestroyBarrier(barrier);

				EXPECT_EQ(seen.load(), CacheGroup::eSecond);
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

	TEST_F(FiberJobSystemTest, StepMatchesThreadPool) {

		constexpr auto bodies = 1024u;
		constexpr auto steps = 180u;

		// Reference: Jolt's own pool, tests only.
		auto reference = PileWorld { bodies * 2u + 16u, 4u };
		const auto referenceScene = PileScene::build(reference.system, bodies, false);
		for (auto idx = 0u; idx < steps; ++idx) {
			ASSERT_EQ(reference.step(), JPH::EPhysicsUpdateError::None);
		}
		const auto expected = hashBodies(reference.system, referenceScene.bodies);

		// once with one cache group, once with two
		for (const auto preferCacheGroup : { 0u, 1u }) {
			auto lanes = LanePolicyConfig {};
			lanes.preferCacheGroup = preferCacheGroup;

			SchedulerModule::structuredRuntimeTest(
				8u,
				lanes,
				[&](nmpt<engine::Scheduler> scheduler_) {
					auto jobSystem = FiberJobSystem { *scheduler_, 4u };

					auto world = PileWorld { bodies * 2u + 16u, 0u };
					const auto scene = PileScene::build(world.system, bodies, false);
					for (auto idx = 0u; idx < steps; ++idx) {
						ASSERT_EQ(world.system.Update(1.F / 60.F, 1, &world.temp, &jobSystem), JPH::EPhysicsUpdateError::None);
					}

					EXPECT_EQ(hashBodies(world.system, scene.bodies), expected) << "preferCacheGroup " << preferCacheGroup;
				},
				SchedulerModule::twoFakeCacheGroups()
			);
		}
	}

	TEST_F(FiberJobSystemTest, StepsOnAFiberThatChangesThreads) {

		constexpr auto bodies = 256u;
		constexpr auto maxSteps = 2'000u;
		constexpr auto wantedMoves = 20u;

		SchedulerModule::structuredRuntimeTest(
			8u,
			[&](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };
				auto world = PileWorld { bodies * 2u + 16u, 0u };
				std::ignore = PileScene::build(world.system, bodies, false);

				auto moves = std::atomic<u32> { 0u };
				auto failures = std::atomic<u32> { 0u };
				auto finished = std::atomic<bool> { false };

				scheduler_->exec(
					task::make_task(
						[&] {
							for (auto idx = 0u; idx < maxSteps && moves.load() < wantedMoves; ++idx) {
								const auto before = std::this_thread::get_id();
								if (world.system.Update(1.F / 60.F, 1, &world.temp, &jobSystem) != JPH::EPhysicsUpdateError::None) {
									failures.fetch_add(1u);
								}
								if (std::this_thread::get_id() != before) { moves.fetch_add(1u); }
							}
							finished.store(true);
						}
					)
				);

				if (not spinUntil([&] { return finished.load(); }, std::chrono::seconds { 60 })) {
					ADD_FAILURE() << "The steps did not finish within the bound.";
					std::fflush(stdout);
					std::quick_exit(1);
				}

				EXPECT_EQ(failures.load(), 0u);
				// Without a change of thread the test would prove nothing.
				EXPECT_GT(moves.load(), 0u);
			}
		);
	}

	TEST_F(FiberJobSystemTest, WaitingForABodyLeavesTheWorkersFree) {

		auto world = PileWorld { 64u, 0u };
		const auto scene = PileScene::build(world.system, 1u, false);
		const auto body = scene.bodies.front();
		const auto& locks = world.system.GetBodyLockInterface();

		expectWaitersParked(
			[&] { return JPH::BodyLockWrite { locks, body }; },
			[&] { return JPH::BodyLockWrite { locks, body }; }
		);
	}

	TEST_F(FiberJobSystemTest, WaitingToReadABodyLeavesTheWorkersFree) {

		auto world = PileWorld { 64u, 0u };
		const auto scene = PileScene::build(world.system, 1u, false);
		const auto body = scene.bodies.front();
		const auto& locks = world.system.GetBodyLockInterface();

		expectWaitersParked(
			[&] { return JPH::BodyLockWrite { locks, body }; },
			[&] { return JPH::BodyLockRead { locks, body }; }
		);
	}

	TEST_F(FiberJobSystemTest, WaitingForAJoltMutexLeavesTheWorkersFree) {

		auto mutex = JPH::Mutex {};

		expectWaitersParked(
			[&] { return std::unique_lock { mutex }; },
			[&] { return std::unique_lock { mutex }; }
		);
	}

	/* Run with --gtest_also_run_disabled_tests on RelWithDebInfo; prints step times, asserts none. */
	TEST_F(FiberJobSystemTest, DISABLED_PileStepTime) {

		constexpr auto bodies = 1024u;
		constexpr auto runs = 5u;
		constexpr auto steps = 180u;

		const auto median = [](ref<Vector<double>> values_) {
			std::ranges::sort(values_);
			return values_[values_.size() / 2uz];
		};

		SchedulerModule::structuredRuntimeTest(
			8u,
			[&](nmpt<engine::Scheduler> scheduler_) {
				auto jobSystem = FiberJobSystem { *scheduler_, 4u };

				auto all = Vector<double> {};
				auto medians = Vector<double> {};
				auto peak = u64 { 0uLL };
				auto overflow = u64 { 0uLL };

				for (auto run = 0u; run < runs; ++run) {
					auto world = PileWorld { bodies * 2u + 16u, 0u };
					auto temp = PhysicsTempAllocator { 128uLL * 1024uLL * 1024uLL };
					std::ignore = PileScene::build(world.system, bodies, false);

					auto times = Vector<double> {};
					for (auto idx = 0u; idx < steps; ++idx) {
						const auto begin = std::chrono::steady_clock::now();
						ASSERT_EQ(world.system.Update(1.F / 60.F, 1, &temp, &jobSystem), JPH::EPhysicsUpdateError::None);
						times.push_back(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count());
					}

					all.insert(all.end(), times.begin(), times.end());
					medians.push_back(median(times));
					peak = std::max(peak, temp.peakBytes());
					overflow += temp.overflowCount();
					std::println("[measure] run {} step p50 {:.1f} us", run, medians.back());
				}

				std::println(
					"[measure] PileWorld limits (not the seam world's): step p50 {:.1f} us over {} steps, temp peakBytes {}, overflows {}",
					median(all),
					all.size(),
					peak,
					overflow
				);
			}
		);
	}
}
