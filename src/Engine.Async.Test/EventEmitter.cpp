#include "pch.h"

/**/

#include "YieldUntil.hpp"
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Engine.Event;
import Engine.Scheduler;
import std;

using namespace hg;

namespace hg::test {
	namespace {
		void runParkedWaitIdle(const u32 workers_);
	}

	// These live in Async.Test because they need the test scheduler engine.

	TEST(EventEmitterFiber, WaitIdleFromFiberWaitsForParkedListenerSingleWorker) {
		runParkedWaitIdle(1);
	}

	TEST(EventEmitterFiber, WaitIdleFromFiberWaitsForParkedListener) {
		runParkedWaitIdle(4);
	}

	TEST(EventEmitterFiber, ParkingListenerCompletesEveryCall) {
		SchedulerModule::structuredRuntimeTest(
			4,
			[](nmpt<engine::Scheduler> s_) {
				struct Local {
					StatelessEventEmitter<TickEvent> emitter {};
					std::atomic<u32> calls { 0 };
					std::atomic<u32> done { 0 };
				};
				auto shared = std::make_shared<Local>();
				constexpr u32 iterations = 200;

				(void)shared->emitter.on([shared](cref<TickEvent>) {
					engine::scheduler::fiber::self::yield();
					shared->calls.fetch_add(1);
				});

				for (u32 i = 0; i < iterations; ++i) {
					s_->exec(
						engine::scheduler::task::make_task(
							[shared] {
								shared->emitter.emit(TickEvent { 1uLL });
								shared->done.fetch_add(1);
							}
						)
					);
				}

				ASSERT_TRUE(yieldUntil([&] { return shared->done.load() == iterations; }));
				EXPECT_EQ(shared->calls.load(), iterations);
			}
		);
	}

	TEST(EventEmitterFiber, SelfRemoveAfterParkingDoesNotWaitOnItself) {
		SchedulerModule::structuredRuntimeTest(
			4,
			[](nmpt<engine::Scheduler> s_) {
				struct Local {
					StatelessEventEmitter<TickEvent> emitter {};
					std::atomic<u32> done { 0 };
					std::atomic<u32> removedOk { 0 };
				};
				auto shared = std::make_shared<Local>();
				constexpr u32 iterations = 100;

				for (u32 i = 0; i < iterations; ++i) {
					s_->exec(
						engine::scheduler::task::make_task(
							[shared] {
								auto handle = std::make_shared<std::atomic<u64>>(0uLL);
								handle->store(shared->emitter.on(
									[shared, handle](cref<TickEvent>) {
										// Park, then self-remove: must not wait on itself.
										engine::scheduler::fiber::self::yield();
										engine::scheduler::fiber::self::yield();
										if (shared->emitter.remove(handle->load())) {
											shared->removedOk.fetch_add(1);
										}
									}
								));
								shared->emitter.emit(TickEvent { 1uLL });
								shared->done.fetch_add(1);
							}
						)
					);
				}

				ASSERT_TRUE(yieldUntil([&] { return shared->done.load() == iterations; }));
				// Every listener runs at least once before anyone else removes it, so each handle is erased exactly once.
				EXPECT_EQ(shared->removedOk.load(), iterations);
			}
		);
	}

	/**/

	namespace {
		void runParkedWaitIdle(const u32 workers_) {
			SchedulerModule::structuredRuntimeTest(
				workers_,
				[](nmpt<engine::Scheduler> s_) {
					struct Shared {
						StatelessEventEmitter<TickEvent> emitter {};
						std::atomic_bool entered { false };
						std::atomic_bool release { false };
						std::atomic_bool finished { false };
						std::atomic_bool waitStarted { false };
						std::atomic_bool idle { false };
						std::atomic_bool idleAfterFinish { false };
						std::atomic<u64> handle { 0uLL };
					};
					auto shared = std::make_shared<Shared>();

					shared->handle = shared->emitter.on(
						[shared](cref<TickEvent>) {
							shared->entered = true;
							while (not shared->release.load()) {
								engine::scheduler::fiber::self::yield();
							}
							shared->finished = true;
						}
					);

					s_->exec(engine::scheduler::task::make_task([shared] { shared->emitter.emit(TickEvent { 1uLL }); }));
					ASSERT_TRUE(yieldUntil([&] { return shared->entered.load(); }));

					s_->exec(
						engine::scheduler::task::make_task(
							[shared] {
								(void)shared->emitter.remove(shared->handle.load());
								shared->waitStarted = true;
								shared->emitter.waitIdle(shared->handle.load());
								shared->idleAfterFinish = shared->finished.load();
								shared->idle = true;
							}
						)
					);

					// Residual window: the flag is set just before waitIdle is entered; closing it needs a production hook.
					ASSERT_TRUE(yieldUntil([&] { return shared->waitStarted.load(); }));
					shared->release = true;
					ASSERT_TRUE(yieldUntil([&] { return shared->idle.load(); }));
					EXPECT_TRUE(shared->idleAfterFinish.load());
				}
			);
		}
	}
}
