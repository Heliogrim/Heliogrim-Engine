#include "pch.h"

/**/

#include "TestCompScheduler.hpp"

import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr u32 stressThreads = 8;
		constexpr u32 stressRounds = 2000;
		constexpr u32 stressBatch = 5;
		// Every acquire creates at most one fiber: a global list this large never destroys a returned fiber.
		constexpr u32 stressCap = stressThreads * stressRounds * stressBatch;

		// Keyed by fiber identity: track ids grow process-wide, so slots modulo a bound can collide between live fibers.
		std::mutex inUseLock;
		std::unordered_set<ptr<fiber::Fiber>> inUse;

		void take(const ptr<fiber::Fiber> fiber_) {
			const auto lck = std::scoped_lock { inUseLock };
			EXPECT_TRUE(inUse.insert(fiber_).second);
		}

		void give(const ptr<fiber::Fiber> fiber_) {
			const auto lck = std::scoped_lock { inUseLock };
			EXPECT_EQ(inUse.erase(fiber_), 1uz);
		}

		void acquireInto(ref<fiber::FiberPool::Local> local_, const u64 count_, ref<Vector<ptr<fiber::Fiber>>> out_) {
			for (u64 i = 0; i < count_; ++i) {
				out_.push_back(local_.acquire());
			}
		}

		void releaseAll(ref<fiber::FiberPool::Local> local_, ref<Vector<ptr<fiber::Fiber>>> fibers_) {
			for (auto* fiber : fibers_) {
				local_.release(std::move(fiber));
			}

			fibers_.clear();
		}
	}

	TEST(FiberPool, LocalReusesOneFiber) {
		fiber::FiberPool pool;
		{
			fiber::FiberPool::Local local { pool };
			for (u32 i = 0; i < 1000; ++i) {
				local.release(local.acquire());
			}
		}

		EXPECT_EQ(pool.created(), 1u);
	}

	TEST(FiberPool, SpillAndRefillMoveBatches) {
		fiber::FiberPool pool;
		fiber::FiberPool::Local a { pool };
		fiber::FiberPool::Local b { pool };

		Vector<ptr<fiber::Fiber>> held;
		acquireInto(a, fiber::FiberPool::localCap + 1uLL, held);
		// the 65th release finds the list full and spills the oldest half
		releaseAll(a, held);
		EXPECT_EQ(pool.created(), 65u);

		acquireInto(b, fiber::FiberPool::batch, held);
		EXPECT_EQ(pool.created(), 65u);

		// b's list and the pool are empty; a's 33 fibers are out of reach
		acquireInto(b, 1uLL, held);
		EXPECT_EQ(pool.created(), 66u);

		releaseAll(b, held);
	}

	TEST(FiberPool, GlobalBoundDestroysExcess) {
		fiber::FiberPool pool { fiber::FiberPool::batch };
		Vector<ptr<fiber::Fiber>> held;
		{
			fiber::FiberPool::Local a { pool };
			for (u32 round = 0; round < 3; ++round) {
				acquireInto(a, 2uLL * fiber::FiberPool::localCap, held);
				releaseAll(a, held);
			}
		}

		// a drained into a pool that keeps exactly its cap; the rest was destroyed
		const auto created = pool.created();
		fiber::FiberPool::Local b { pool };
		acquireInto(b, fiber::FiberPool::batch, held);
		EXPECT_EQ(pool.created(), created);

		acquireInto(b, 1uLL, held);
		EXPECT_EQ(pool.created(), created + 1u);

		releaseAll(b, held);
	}

	TEST(FiberPool, IdleSpillReachesOtherWorkers) {
		fiber::FiberPool pool;
		fiber::FiberPool::Local a { pool };
		fiber::FiberPool::Local b { pool };
		Vector<ptr<fiber::Fiber>> held;

		auto round = [&] {
			acquireInto(a, 16uLL, held);
			releaseAll(b, held);
			b.idle();
		};

		round();
		round();
		const auto created = pool.created();

		for (u32 i = 0; i < 10; ++i) {
			round();
		}

		EXPECT_EQ(pool.created(), created);
	}

	TEST(FiberPool, IdleKeepsReserveLocal) {
		fiber::FiberPool pool;
		fiber::FiberPool::Local c { pool };
		fiber::FiberPool::Local d { pool };
		Vector<ptr<fiber::Fiber>> held;

		acquireInto(c, fiber::FiberPool::reserve, held);
		releaseAll(c, held);
		c.idle();

		// nothing was spilled, so another Local finds the pool empty and creates
		acquireInto(d, 1uLL, held);
		EXPECT_EQ(pool.created(), fiber::FiberPool::reserve + 1uLL);

		releaseAll(d, held);
	}

	TEST(FiberPool, StressCrossWorkerRelease) {
		// A failed earlier run (or --gtest_repeat iteration) may leave fibers marked.
		inUse.clear();
		fiber::FiberPool pool { stressCap };
		std::mutex mtx;
		std::array<Vector<ptr<fiber::Fiber>>, stressThreads> queues;

		{
			Vector<std::jthread> threads;
			for (u32 t = 0; t < stressThreads; ++t) {
				threads.emplace_back(
					[&, t] {
						fiber::FiberPool::Local local { pool };
						const auto next = (t + 1) % stressThreads;

						for (u32 round = 0; round < stressRounds; ++round) {
							Vector<ptr<fiber::Fiber>> out;
							for (u32 i = 0; i < stressBatch; ++i) {
								auto* const fiber = local.acquire();
								take(fiber);
								out.push_back(fiber);
							}

							Vector<ptr<fiber::Fiber>> in;
							{
								std::scoped_lock lck { mtx };
								queues[next].insert(queues[next].end(), out.begin(), out.end());
								in.swap(queues[t]);
							}

							for (auto* fiber : in) {
								give(fiber);
								local.release(std::move(fiber));
							}
						}
					}
				);
			}
		}

		// leftovers still queued at the end return through a fresh Local
		{
			fiber::FiberPool::Local local { pool };
			for (auto& queue : queues) {
				for (auto* fiber : queue) {
					give(fiber);
					local.release(std::move(fiber));
				}
			}
		}

		// every fiber came back: taking all of them creates none
		const auto created = pool.created();
		fiber::FiberPool::Local local { pool };
		Vector<ptr<fiber::Fiber>> held;
		acquireInto(local, created, held);
		EXPECT_EQ(pool.created(), created);

		releaseAll(local, held);
	}

	TEST(FiberPool, SchedulerReusesFibers) {
		SchedulerModule::structuredRuntimeTest(
			[](nmpt<engine::Scheduler> s_) {
				auto* const scheduler = static_cast<ptr<engine::TestCompScheduler>>(s_.get());
				const auto before = scheduler->testGetFiberPool().created();

				std::latch done { 2000 };
				for (u32 i = 0; i < 2000; ++i) {
					s_->exec(task::make_task([&] { done.count_down(); }));
				}

				done.wait();
				// non-yielding tasks need at most one fiber per worker; the slack covers one unrelated parked task per worker
				EXPECT_LE(scheduler->testGetFiberPool().created() - before, 2 * s_->getWorkerCount());
			}
		);
	}
}
