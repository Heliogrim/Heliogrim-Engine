#include "pch.h"

/**/

import Engine.Event;
import std;

using namespace hg;

namespace EventModule {
	namespace {
		class CancelableEvent final :
			public StatefulEvent {
		public:
			inline static constexpr event_type_id typeId { "CancelableEvent"_typeId };

			explicit CancelableEvent(const int value_ = 0) noexcept :
				value(value_) {}

			[[nodiscard]] bool canceled() const noexcept override { return _canceled; }

			void cancel() noexcept override { _canceled = true; }

			int value;

		private:
			bool _canceled = false;
		};
	}

	/* Stateless Emitter */

	TEST(StatelessEmitterTest, RemoveUnknownHandleFails) {
		StatelessEventEmitter<TickEvent> emitter {};
		EXPECT_FALSE(emitter.remove(42uLL));
	}

	TEST(StatelessEmitterTest, RemoveIsOneShot) {
		StatelessEventEmitter<TickEvent> emitter {};
		const auto handle = emitter.on([](cref<TickEvent>) {});

		EXPECT_TRUE(emitter.remove(handle));
		EXPECT_FALSE(emitter.remove(handle));
	}

	TEST(StatelessEmitterTest, HandlesAreUniqueAndNonZero) {
		StatelessEventEmitter<TickEvent> emitter {};

		const auto a = emitter.on([](cref<TickEvent>) {});
		const auto b = emitter.on([](cref<TickEvent>) {});

		EXPECT_NE(a, 0uLL);
		EXPECT_NE(a, b);
	}

	TEST(StatelessEmitterTest, AllListenersReceiveEvent) {
		StatelessEventEmitter<TickEvent> emitter {};
		int a = 0, b = 0;
		(void)emitter.on([&a](cref<TickEvent> e_) { a += static_cast<int>(e_.tick); });
		(void)emitter.on([&b](cref<TickEvent> e_) { b += static_cast<int>(e_.tick); });

		emitter.emit(TickEvent { 3uLL });

		EXPECT_EQ(a, 3);
		EXPECT_EQ(b, 3);
	}

	TEST(StatelessEmitterTest, RemovedListenerIsNotInvoked) {
		StatelessEventEmitter<TickEvent> emitter {};
		int calls = 0;
		const auto handle = emitter.on([&calls](cref<TickEvent>) { ++calls; });

		emitter.emit(TickEvent { 1uLL });
		(void)emitter.remove(handle);
		emitter.emit(TickEvent { 1uLL });

		EXPECT_EQ(calls, 1);
	}

	TEST(StatelessEmitterTest, EmitViaPointer) {
		StatelessEventEmitter<TickEvent> emitter {};
		u64 seen = 0uLL;
		(void)emitter.on([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		TickEvent event { 9uLL };
		emitter.emit(&event);

		EXPECT_EQ(seen, 9uLL);
	}

	TEST(StatelessEmitterTest, ListenerMayMutateEmitterWhileEmitting) {
		// Listeners run outside the emitter lock, so reentrant on/remove must not deadlock.
		StatelessEventEmitter<TickEvent> emitter {};
		int calls = 0;
		u64 other = 0uLL;
		const auto self = emitter.on([&](cref<TickEvent>) {
			++calls;
			other = emitter.on([](cref<TickEvent>) {});
		});

		EXPECT_NO_THROW(emitter.emit(TickEvent { 1uLL }));
		EXPECT_EQ(calls, 1);
		EXPECT_NE(other, 0uLL);
		EXPECT_TRUE(emitter.remove(self));
		EXPECT_TRUE(emitter.remove(other));
	}

	TEST(StatelessEmitterTest, AddDuringEmitIsNotCalledByThatEmit) {
		StatelessEventEmitter<TickEvent> emitter {};
		int added = 0;
		(void)emitter.on([&](cref<TickEvent>) { (void)emitter.on([&](cref<TickEvent>) { ++added; }); });

		emitter.emit(TickEvent { 1uLL });
		EXPECT_EQ(added, 0);
	}

	TEST(StatelessEmitterTest, RemovedBeforeItsTurnIsNotCalled) {
		StatelessEventEmitter<TickEvent> emitter {};
		int calls = 0;
		u64 a = 0uLL, b = 0uLL;
		const auto kill = [&](cref<TickEvent>) {
			++calls;
			(void)emitter.remove(a);
			(void)emitter.remove(b);
		};
		a = emitter.on(kill);
		b = emitter.on(kill);

		emitter.emit(TickEvent { 1uLL });
		// Whichever ran first removed both (itself re-entrantly, sibling not running): exactly one call.
		EXPECT_EQ(calls, 1);
	}

	TEST(StatelessEmitterTest, SelfRemoveDoesNotDeadlock) {
		StatelessEventEmitter<TickEvent> emitter {};
		int calls = 0;
		bool removed = false;
		u64 handle = 0uLL;
		handle = emitter.on([&](cref<TickEvent>) {
			++calls;
			removed = emitter.remove(handle);
			// Second remove of the same handle from inside its own call: still re-entrant, must not wait.
			(void)emitter.remove(handle);
		});

		emitter.emit(TickEvent { 1uLL });
		emitter.emit(TickEvent { 1uLL });

		EXPECT_TRUE(removed);
		EXPECT_EQ(calls, 1);
	}

	TEST(StatelessEmitterTest, SiblingRemoveFromListenerDoesNotWait) {
		StatelessEventEmitter<TickEvent> emitter {};
		const auto victim = emitter.on([](cref<TickEvent>) {});
		bool removed = false;
		(void)emitter.on([&](cref<TickEvent>) { removed = emitter.remove(victim); });

		emitter.emit(TickEvent { 1uLL });

		// The victim is only ever removed by the sibling; whether it ran before is irrelevant, nothing waits.
		EXPECT_TRUE(removed);
		EXPECT_FALSE(emitter.remove(victim));
	}

	TEST(StatelessEmitterTest, ThrowingListenerDoesNotBlockRemove) {
		StatelessEventEmitter<TickEvent> emitter {};
		// The listener only exists to throw; -Wmissing-noreturn cannot be satisfied on a lambda.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-noreturn"
		const auto handle = emitter.on([](cref<TickEvent>) { throw std::runtime_error("boom"); });
#pragma clang diagnostic pop

		EXPECT_THROW(emitter.emit(TickEvent { 1uLL }), std::runtime_error);
		// Active entry was released by the scope guard: remove must return, not spin.
		EXPECT_TRUE(emitter.remove(handle));
	}

	namespace {
		template <typename Pred_>
		bool waitFor(Pred_&& pred_) {
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (not pred_()) {
				if (std::chrono::steady_clock::now() > deadline) {
					return false;
				}
				std::this_thread::yield();
			}
			return true;
		}
	}

	TEST(StatelessEmitterTest, RemoveWaitsForInFlightListener) {
		StatelessEventEmitter<TickEvent> emitter {};
		std::atomic_bool entered { false }, release { false }, finished { false }, removeStarted { false },
			removeReturned { false };

		const auto handle = emitter.on([&](cref<TickEvent>) {
			entered.store(true);
			while (not release.load()) { std::this_thread::yield(); }
			finished.store(true);
		});

		std::thread emitting { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(waitFor([&] { return entered.load(); }));

		bool finishedAtReturn = false;
		std::thread removing {
			[&] {
				removeStarted.store(true);
				(void)emitter.remove(handle);
				finishedAtReturn = finished.load();
				removeReturned.store(true);
			}
		};

		// One-sided: the listener is still held back, so remove cannot have returned yet.
		ASSERT_TRUE(waitFor([&] { return removeStarted.load(); }));
		EXPECT_FALSE(removeReturned.load());

		release.store(true);
		removing.join();
		emitting.join();
		EXPECT_TRUE(finishedAtReturn);
	}

	TEST(StatelessEmitterTest, SecondRemoveOfRunningHandleWaits) {
		StatelessEventEmitter<TickEvent> emitter {};
		std::atomic_bool entered { false }, release { false }, finished { false };
		std::atomic_bool aStarted { false }, bStarted { false }, aDone { false }, bDone { false };

		const auto handle = emitter.on([&](cref<TickEvent>) {
			entered.store(true);
			while (not release.load()) { std::this_thread::yield(); }
			finished.store(true);
		});

		std::thread emitting { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(waitFor([&] { return entered.load(); }));

		// Whichever remove erases the entry, the other must wait for the running call as well.
		bool firstRemoved = false, secondRemoved = false, firstFinished = false, secondFinished = false;
		std::thread removeA {
			[&] {
				aStarted.store(true);
				firstRemoved = emitter.remove(handle);
				firstFinished = finished.load();
				aDone.store(true);
			}
		};
		std::thread removeB {
			[&] {
				bStarted.store(true);
				secondRemoved = emitter.remove(handle);
				secondFinished = finished.load();
				bDone.store(true);
			}
		};

		// Release only once both removers are underway, and neither has returned while the listener is held back.
		ASSERT_TRUE(waitFor([&] { return aStarted.load() && bStarted.load(); }));
		EXPECT_FALSE(aDone.load());
		EXPECT_FALSE(bDone.load());

		release.store(true);
		removeA.join();
		removeB.join();
		emitting.join();
		EXPECT_NE(firstRemoved, secondRemoved);
		EXPECT_TRUE(firstFinished);
		EXPECT_TRUE(secondFinished);
	}

	TEST(StatelessEmitterTest, RemoveReleasesListenerStateBeforeReturning) {
		StatelessEventEmitter<TickEvent> emitter {};
		std::atomic_bool entered { false }, release { false };

		auto token = std::make_shared<int>(1);
		const std::weak_ptr<int> observer { token };
		const auto handle = emitter.on(
			[token = std::move(token), &entered, &release](cref<TickEvent>) {
				entered.store(true);
				while (not release.load()) { std::this_thread::yield(); }
			}
		);

		std::thread emitting { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(waitFor([&] { return entered.load(); }));

		std::thread releasing { [&] { release.store(true); } };
		(void)emitter.remove(handle);

		// The emitting thread's last reference must be gone once remove returned.
		EXPECT_TRUE(observer.expired());

		releasing.join();
		emitting.join();
	}

	TEST(StatelessEmitterTest, RemoveOfUnreachedListenerReleasesItsState) {
		StatelessEventEmitter<TickEvent> emitter {};
		std::atomic_bool entered { false }, release { false };
		std::atomic_int first { -1 };

		std::array<std::weak_ptr<int>, 2> observers {};
		std::array<StatelessEventEmitter<TickEvent>::handle_type, 2> handles {};
		for (int idx = 0; idx < 2; ++idx) {
			auto token = std::make_shared<int>(idx);
			observers[idx] = token;
			handles[idx] = emitter.on(
				[token = std::move(token), idx, &entered, &release, &first](cref<TickEvent>) {
					// Whichever listener runs first parks; the other one is still unreached by the snapshot walk.
					if (not entered.exchange(true)) {
						first.store(idx);
						while (not release.load()) { std::this_thread::yield(); }
					}
				}
			);
		}

		std::thread emitting { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(waitFor([&] { return first.load() >= 0; }));

		const auto other = 1 - first.load();
		EXPECT_TRUE(emitter.remove(handles[other]));
		EXPECT_TRUE(observers[other].expired());
		EXPECT_FALSE(observers[first.load()].expired());

		release.store(true);
		emitting.join();
	}

	TEST(StatefulEmitterTest, RemoveWaitsForInFlightListener) {
		StatefulEventEmitter<CancelableEvent> emitter {};
		std::atomic_bool entered { false }, release { false }, finished { false }, removeStarted { false },
			removeReturned { false };

		const auto handle = emitter.on([&](ref<CancelableEvent>) {
			entered.store(true);
			while (not release.load()) { std::this_thread::yield(); }
			finished.store(true);
		});

		std::thread emitting {
			[&] {
				CancelableEvent event {};
				emitter.emit(event);
			}
		};
		ASSERT_TRUE(waitFor([&] { return entered.load(); }));

		bool finishedAtReturn = false;
		std::thread removing {
			[&] {
				removeStarted.store(true);
				(void)emitter.remove(handle);
				finishedAtReturn = finished.load();
				removeReturned.store(true);
			}
		};

		ASSERT_TRUE(waitFor([&] { return removeStarted.load(); }));
		EXPECT_FALSE(removeReturned.load());

		release.store(true);
		removing.join();
		emitting.join();
		EXPECT_TRUE(finishedAtReturn);
	}

	TEST(StatelessEmitterTest, StressEmitRemoveNoCallAfterRemove) {
		StatelessEventEmitter<TickEvent> emitter {};
		constexpr int rounds = 2000;
		constexpr int emitters = 3;

		std::atomic_bool stop { false };
		std::atomic_int violations { 0 };
		std::atomic_int inFlight { 0 };

		std::vector<std::thread> threads {};
		for (int e = 0; e < emitters; ++e) {
			threads.emplace_back([&] {
				while (not stop.load()) { emitter.emit(TickEvent { 1uLL }); }
			});
		}

		for (int i = 0; i < rounds; ++i) {
			// "dead" is set only after remove returned; a listener observing it set is a call after remove.
			auto dead = std::make_shared<std::atomic_bool>(false);
			const auto handle = emitter.on(
				[dead, &violations, &inFlight](cref<TickEvent>) {
					inFlight.fetch_add(1);
					if (dead->load()) { violations.fetch_add(1); }
					std::this_thread::yield();
					if (dead->load()) { violations.fetch_add(1); }
					inFlight.fetch_sub(1);
				}
			);
			std::this_thread::yield();
			(void)emitter.remove(handle);
			dead->store(true);
		}

		stop.store(true);
		for (auto& t : threads) { t.join(); }

		EXPECT_EQ(violations.load(), 0);
		EXPECT_EQ(inFlight.load(), 0);
	}

	/* Stateful Emitter */

	TEST(StatefulEmitterTest, ListenerMayMutateEvent) {
		StatefulEventEmitter<CancelableEvent> emitter {};
		(void)emitter.on([](ref<CancelableEvent> e_) { e_.value += 10; });

		CancelableEvent event { 1 };
		emitter.emit(event);

		EXPECT_EQ(event.value, 11);
	}

	TEST(StatefulEmitterTest, CancelStopsPropagation) {
		StatefulEventEmitter<CancelableEvent> emitter {};
		int first = 0, second = 0;
		// unordered_map iteration order is unspecified: whichever runs first cancels, the other must not run.
		(void)emitter.on([&first](ref<CancelableEvent> e_) { ++first; e_.cancel(); });
		(void)emitter.on([&second](ref<CancelableEvent> e_) { ++second; e_.cancel(); });

		CancelableEvent event {};
		emitter.emit(event);

		EXPECT_EQ(first + second, 1);
		EXPECT_TRUE(event.canceled());
	}

	TEST(StatefulEmitterTest, UncanceledEventReachesAllListeners) {
		StatefulEventEmitter<CancelableEvent> emitter {};
		int calls = 0;
		(void)emitter.on([&calls](ref<CancelableEvent>) { ++calls; });
		(void)emitter.on([&calls](ref<CancelableEvent>) { ++calls; });

		CancelableEvent event {};
		emitter.emit(&event);

		EXPECT_EQ(calls, 2);
		EXPECT_FALSE(event.canceled());
	}

	TEST(StatefulEmitterTest, RemoveUnknownHandleFails) {
		StatefulEventEmitter<CancelableEvent> emitter {};
		EXPECT_FALSE(emitter.remove(7uLL));
	}

	/* Global Emitter */

	TEST(GlobalEmitterTest, EmitWithoutListenersIsNoop) {
		GlobalEventEmitter emitter {};
		EXPECT_NO_THROW(emitter.emit<TickEvent>(1uLL));
		CancelableEvent event {};
		EXPECT_NO_THROW(emitter.emit(event));
	}

	TEST(GlobalEmitterTest, RemoveWithoutRegisteredTypeFails) {
		GlobalEventEmitter emitter {};
		EXPECT_FALSE(emitter.remove<TickEvent>(1uLL));
	}

	TEST(GlobalEmitterTest, StatelessListenerReceivesConstructedEvent) {
		GlobalEventEmitter emitter {};
		u64 seen = 0uLL;
		(void)emitter.on<TickEvent>([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		emitter.emit<TickEvent>(77uLL);

		EXPECT_EQ(seen, 77uLL);
	}

	TEST(GlobalEmitterTest, StatefulListenerCanCancel) {
		GlobalEventEmitter emitter {};
		(void)emitter.on<CancelableEvent>([](ref<CancelableEvent> e_) { e_.cancel(); });

		CancelableEvent event {};
		emitter.emit(event);

		EXPECT_TRUE(event.canceled());
	}

	TEST(GlobalEmitterTest, EventTypesAreIsolated) {
		GlobalEventEmitter emitter {};
		int tickCalls = 0, cancelCalls = 0;
		(void)emitter.on<TickEvent>([&tickCalls](cref<TickEvent>) { ++tickCalls; });
		(void)emitter.on<CancelableEvent>([&cancelCalls](ref<CancelableEvent>) { ++cancelCalls; });

		emitter.emit<TickEvent>(1uLL);

		EXPECT_EQ(tickCalls, 1);
		EXPECT_EQ(cancelCalls, 0);
	}

	TEST(GlobalEmitterTest, RemoveStopsDelivery) {
		GlobalEventEmitter emitter {};
		int calls = 0;
		const auto handle = emitter.on<TickEvent>([&calls](cref<TickEvent>) { ++calls; });

		emitter.emit<TickEvent>(1uLL);
		EXPECT_TRUE(emitter.remove<TickEvent>(handle));
		emitter.emit<TickEvent>(1uLL);

		EXPECT_EQ(calls, 1);
		EXPECT_FALSE(emitter.remove<TickEvent>(handle));
	}

	TEST(GlobalEmitterTest, EmitViaPointerDispatchesByStaticType) {
		GlobalEventEmitter emitter {};
		u64 seen = 0uLL;
		(void)emitter.on<TickEvent>([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		const TickEvent event { 5uLL };
		emitter.emit(const_cast<ptr<TickEvent>>(&event));

		EXPECT_EQ(seen, 5uLL);
	}

	TEST(GlobalEmitterTest, ConcurrentFirstOnAndEmit) {
		// Concurrent first-use of many event types races on the internal map; must not corrupt it.
		GlobalEventEmitter emitter {};
		std::atomic_bool go { false };
		std::atomic<u64> seen { 0uLL };

		std::vector<std::thread> threads {};
		for (int t = 0; t < 4; ++t) {
			threads.emplace_back([&] {
				while (not go.load()) { std::this_thread::yield(); }
				for (int i = 0; i < 2000; ++i) {
					if (i % 2 == 0) {
						const auto h = emitter.on<TickEvent>([&](cref<TickEvent>) { seen.fetch_add(1); });
						emitter.emit<TickEvent>(1uLL);
						(void)emitter.remove<TickEvent>(h);
					} else {
						CancelableEvent event {};
						emitter.emit(event);
						const auto h = emitter.on<CancelableEvent>([](ref<CancelableEvent>) {});
						(void)emitter.remove<CancelableEvent>(h);
					}
				}
			});
		}
		go.store(true);
		for (auto& t : threads) { t.join(); }
		EXPECT_GE(seen.load(), 4uLL * 1000uLL);
	}
}
