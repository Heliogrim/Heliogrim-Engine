#include "pch.h"

/**/

// Lives here, not in Engine.Event.Test: it needs the scheduler's fibers, which Event.Test does not link.
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Engine.Async;
import Engine.Event;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg;

namespace hg::test {
	namespace {
		template <typename Pred_>
		bool waitFor(Pred_&& pred_, const u32 ms_) {
			for (u32 i = 0; i < ms_ && not pred_(); ++i) {
				engine::scheduler::thread::self::sleepFor(1);
			}
			return pred_();
		}

		struct Shared {
			StatelessEventEmitter<TickEvent> emitter {};
			std::atomic_bool entered { false };
			std::atomic_bool release { false };
			std::atomic_bool finished { false };
			std::atomic_bool removeStarted { false };
			std::atomic_bool removed { false };
			std::atomic_bool removedAfterFinish { false };
			std::atomic_bool done { false };
			std::atomic<u64> handle { 0uLL };
		};

		void runParkedRemove(const u32 workers_) {
			SchedulerModule::structuredRuntimeTest(
				workers_,
				[](nmpt<engine::Scheduler> s_) {
					auto shared = std::make_shared<Shared>();

					shared->handle = shared->emitter.on(
						[shared](cref<TickEvent>) {
							shared->entered = true;
							while (not shared->release.load()) {
								::hg::yield();
							}
							shared->finished = true;
						}
					);

					s_->exec(engine::scheduler::task::make_task([shared] { shared->emitter.emit(TickEvent { 1uLL }); }));
					ASSERT_TRUE(waitFor([&] { return shared->entered.load(); }, 20'000));

					s_->exec(
						engine::scheduler::task::make_task(
							[shared] {
								shared->removeStarted = true;
								(void)shared->emitter.remove(shared->handle.load());
								shared->removedAfterFinish = shared->finished.load();
								shared->removed = true;
							}
						)
					);

					// Remove must stay blocked while the listener is parked.
					ASSERT_TRUE(waitFor([&] { return shared->removeStarted.load(); }, 20'000));
					EXPECT_FALSE(waitFor([&] { return shared->removed.load(); }, 50));

					shared->release = true;
					ASSERT_TRUE(waitFor([&] { return shared->removed.load(); }, 20'000));
					EXPECT_TRUE(shared->removedAfterFinish.load());
				}
			);
		}
	}

	TEST(EventEmitterFiber, RemoveFromFiberWaitsForParkedListenerSingleWorker) {
		runParkedRemove(1);
	}

	TEST(EventEmitterFiber, RemoveFromFiberWaitsForParkedListener) {
		runParkedRemove(4);
	}

	TEST(EventEmitterFiber, ParkingListenerResumesOnAnotherWorker) {
		SchedulerModule::structuredRuntimeTest(
			4,
			[](nmpt<engine::Scheduler> s_) {
				struct Local {
					StatelessEventEmitter<TickEvent> emitter {};
					std::atomic<u32> calls { 0 };
					std::atomic<u32> done { 0 };
					std::atomic<u32> migrated { 0 };
				};
				auto shared = std::make_shared<Local>();
				constexpr u32 iterations = 200;

				(void)shared->emitter.on(
					[shared](cref<TickEvent>) {
						const auto before = std::this_thread::get_id();
						::hg::yield();
						if (std::this_thread::get_id() != before) {
							shared->migrated.fetch_add(1);
						}

						shared->calls.fetch_add(1);
					}
				);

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

				ASSERT_TRUE(waitFor([&] { return shared->done.load() == iterations; }, 20'000));
				EXPECT_EQ(shared->calls.load(), iterations);

				if (shared->migrated.load() == 0u) {
					GTEST_SKIP() << "No fiber migrated to another worker in this run.";
				}
			}
		);
	}

	TEST(EventEmitterFiber, ReentrantRemoveOnMigratedFiber) {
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
								auto handle = std::make_shared<u64>(0uLL);
								*handle = shared->emitter.on(
									[shared, handle](cref<TickEvent>) {
										// Park, possibly migrating to another worker thread, then self-remove: must not wait on itself.
										::hg::yield();
										::hg::yield();
										if (shared->emitter.remove(*handle)) {
											shared->removedOk.fetch_add(1);
										}
									}
								);
								shared->emitter.emit(TickEvent { 1uLL });
								shared->done.fetch_add(1);
							}
						)
					);
				}

				ASSERT_TRUE(waitFor([&] { return shared->done.load() == iterations; }, 20'000));
				// Every listener runs at least once before anyone else removes it, so each handle is erased exactly once.
				EXPECT_EQ(shared->removedOk.load(), iterations);
			}
		);
	}
}
