#include "pch.h"

/**/

#include "../Engine.Async.Test/YieldUntil.hpp"

import Engine.Event;
import std;

using namespace hg;

namespace hg::test {
	namespace {
		class CancelableEvent final :
			public StatefulEvent {
		public:
			inline static constexpr event_type_id typeId { "CancelableEvent"_typeId };

			explicit CancelableEvent(const int value_ = 0) noexcept :
				value(value_) {}

		public:
			int value;

		private:
			bool _canceled = false;

		public:
			[[nodiscard]] bool canceled() const noexcept override { return _canceled; }

			void cancel() noexcept override { _canceled = true; }
		};

		void emitOne(ref<StatelessEventEmitter<TickEvent>> emitter_);

		void emitOne(ref<StatefulEventEmitter<CancelableEvent>> emitter_);

		template <typename Event_, typename Emit_>
		void expectGlobalWaitIdleWaits(Emit_&& emit_);
	}

	template <typename Emitter_>
	class EmitterTest :
		public ::testing::Test {};

	using EmitterTypes = ::testing::Types<StatelessEventEmitter<TickEvent>, StatefulEventEmitter<CancelableEvent>>;

	TYPED_TEST_SUITE(EmitterTest, EmitterTypes);

	/* Both Emitters */

	TYPED_TEST(EmitterTest, RemoveUnknownHandleFails) {
		auto emitter = TypeParam {};
		EXPECT_FALSE(emitter.remove(42uLL));
	}

	TYPED_TEST(EmitterTest, SelfRemoveDoesNotDeadlock) {
		auto emitter = TypeParam {};
		auto calls = 0;
		auto removed = false;
		auto handle = typename TypeParam::handle_type { 0uLL };
		handle = emitter.on([&](auto&&) {
			++calls;
			removed = emitter.remove(handle);
			// Second remove of the same handle from inside its own call: still re-entrant, must not wait.
			(void)emitter.remove(handle);
		});

		emitOne(emitter);
		emitOne(emitter);

		EXPECT_TRUE(removed);
		EXPECT_EQ(calls, 1);
	}

	TYPED_TEST(EmitterTest, WaitIdleWaitsForRunningCall) {
		auto emitter = TypeParam {};
		auto entered = std::atomic_bool { false };
		auto release = std::atomic_bool { false };
		auto finished = std::atomic_bool { false };
		auto waitStarted = std::atomic_bool { false };

		const auto handle = emitter.on([&](auto&&) {
			entered.store(true);
			while (not release.load()) { std::this_thread::yield(); }
			finished.store(true);
		});

		auto emitting = std::thread { [&] { emitOne(emitter); } };
		ASSERT_TRUE(yieldUntil([&] { return entered.load(); }));

		auto finishedAtReturn = false;
		auto waiting = std::thread {
			[&] {
				(void)emitter.remove(handle);
				waitStarted.store(true);
				emitter.waitIdle(handle);
				finishedAtReturn = finished.load();
			}
		};

		// Residual window: the flag is set just before waitIdle is entered, so a release landing in between could let an
		// early-returning waitIdle pass; closing it needs a production hook.
		ASSERT_TRUE(yieldUntil([&] { return waitStarted.load(); }));
		release.store(true);
		waiting.join();
		emitting.join();

		EXPECT_TRUE(finishedAtReturn);
	}

	TYPED_TEST(EmitterTest, NoCallStartsAfterRemoveReturns) {
		auto emitter = TypeParam {};
		auto entered = std::atomic_bool { false };
		auto release = std::atomic_bool { false };
		auto removed = std::atomic_bool { false };
		auto calls = std::atomic_int { 0 };

		const auto handle = emitter.on([&](auto&&) {
			calls.fetch_add(1);
			entered.store(true);
			while (not release.load()) { std::this_thread::yield(); }
		});

		auto emitting = std::thread { [&] { emitOne(emitter); } };
		ASSERT_TRUE(yieldUntil([&] { return entered.load(); }));

		auto removing = std::thread {
			[&] {
				(void)emitter.remove(handle);
				removed.store(true);
			}
		};

		// remove never blocks: it returns while the first call is still parked.
		ASSERT_TRUE(yieldUntil([&] { return removed.load(); }));
		emitOne(emitter);

		release.store(true);
		removing.join();
		emitting.join();

		EXPECT_EQ(calls.load(), 1);
	}

#ifdef _DEBUG
	TYPED_TEST(EmitterTest, WaitIdleFromOwnListenerAsserts) {
		EXPECT_DEATH(
			{
				auto emitter = TypeParam {};
				auto handle = typename TypeParam::handle_type { 0uLL };
				handle = emitter.on([&](auto&&) { emitter.waitIdle(handle); });
				emitOne(emitter);
			},
			"waitIdle called from a listener of this emitter"
		);
	}

	TYPED_TEST(EmitterTest, DestroyDuringCallAsserts) {
		EXPECT_DEATH(
			{
				auto emitter = std::make_unique<TypeParam>();
				(void)emitter->on([&](auto&&) { emitter.reset(); });
				emitOne(*emitter);
			},
			"destroyed during an emit"
		);
	}
#endif

	/* Stateless Emitter */

	TEST(StatelessEmitterTest, RemoveIsOneShot) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		const auto handle = emitter.on([](cref<TickEvent>) {});

		EXPECT_TRUE(emitter.remove(handle));
		EXPECT_FALSE(emitter.remove(handle));
	}

	TEST(StatelessEmitterTest, HandlesAreUniqueAndNonZero) {
		auto emitter = StatelessEventEmitter<TickEvent> {};

		const auto a = emitter.on([](cref<TickEvent>) {});
		const auto b = emitter.on([](cref<TickEvent>) {});

		EXPECT_NE(a, 0uLL);
		EXPECT_NE(a, b);
	}

	TEST(StatelessEmitterTest, AllListenersReceiveEvent) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		auto a = 0;
		auto b = 0;
		(void)emitter.on([&a](cref<TickEvent> e_) { a += static_cast<int>(e_.tick); });
		(void)emitter.on([&b](cref<TickEvent> e_) { b += static_cast<int>(e_.tick); });

		emitter.emit(TickEvent { 3uLL });

		EXPECT_EQ(a, 3);
		EXPECT_EQ(b, 3);
	}

	TEST(StatelessEmitterTest, RemovedListenerIsNotInvoked) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		int calls = 0;
		const auto handle = emitter.on([&calls](cref<TickEvent>) { ++calls; });

		emitter.emit(TickEvent { 1uLL });
		(void)emitter.remove(handle);
		emitter.emit(TickEvent { 1uLL });

		EXPECT_EQ(calls, 1);
	}

	TEST(StatelessEmitterTest, EmitViaPointer) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		u64 seen = 0uLL;
		(void)emitter.on([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		auto event = TickEvent { 9uLL };
		emitter.emit(&event);

		EXPECT_EQ(seen, 9uLL);
	}

	TEST(StatelessEmitterTest, ListenerMayMutateEmitterWhileEmitting) {
		// Listeners run outside the emitter lock, so reentrant on/remove must not deadlock.
		auto emitter = StatelessEventEmitter<TickEvent> {};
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
		auto emitter = StatelessEventEmitter<TickEvent> {};
		int added = 0;
		(void)emitter.on([&](cref<TickEvent>) { (void)emitter.on([&](cref<TickEvent>) { ++added; }); });

		emitter.emit(TickEvent { 1uLL });
		EXPECT_EQ(added, 0);
	}

	TEST(StatelessEmitterTest, RemovedBeforeItsTurnIsNotCalled) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		int calls = 0;
		auto a = 0uLL;
		auto b = 0uLL;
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

	TEST(StatelessEmitterTest, SiblingRemoveFromListenerDoesNotWait) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		const auto victim = emitter.on([](cref<TickEvent>) {});
		bool removed = false;
		(void)emitter.on([&](cref<TickEvent>) { removed = emitter.remove(victim); });

		emitter.emit(TickEvent { 1uLL });

		// The victim is only ever removed by the sibling; whether it ran before is irrelevant, nothing waits.
		EXPECT_TRUE(removed);
		EXPECT_FALSE(emitter.remove(victim));
	}

	TEST(StatelessEmitterTest, ThrowingListenerDoesNotBlockRemove) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		// The listener only exists to throw; -Wmissing-noreturn cannot be satisfied on a lambda.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-noreturn"
		const auto handle = emitter.on([](cref<TickEvent>) { throw std::runtime_error("boom"); });
#pragma clang diagnostic pop

		EXPECT_THROW(emitter.emit(TickEvent { 1uLL }), std::runtime_error);
		// Active entry was released by the scope guard: remove must return, not spin.
		EXPECT_TRUE(emitter.remove(handle));
		emitter.waitIdle(handle);
	}

	TEST(StatelessEmitterTest, RemoveReleasesListenerStateBeforeReturning) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		auto entered = std::atomic_bool { false };
		auto release = std::atomic_bool { false };

		auto token = std::make_shared<int>(1);
		const auto observer = std::weak_ptr<int> { token };
		const auto handle = emitter.on(
			[token = std::move(token), &entered, &release](cref<TickEvent>) {
				entered.store(true);
				while (not release.load()) { std::this_thread::yield(); }
			}
		);

		auto emitting = std::thread { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(yieldUntil([&] { return entered.load(); }));

		auto waitStarted = std::atomic_bool { false };
		auto releasing = std::thread {
			[&] {
				ASSERT_TRUE(yieldUntil([&] { return waitStarted.load(); }));
				release.store(true);
			}
		};
		(void)emitter.remove(handle);
		waitStarted.store(true);
		emitter.waitIdle(handle);

		// The emitting thread's last reference must be gone once the wait returned.
		EXPECT_TRUE(observer.expired());

		releasing.join();
		emitting.join();
	}

	TEST(StatelessEmitterTest, RemoveOfUnreachedListenerReleasesItsState) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		auto entered = std::atomic_bool { false };
		auto release = std::atomic_bool { false };
		auto first = std::atomic_int { -1 };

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

		auto emitting = std::thread { [&] { emitter.emit(TickEvent { 1uLL }); } };
		ASSERT_TRUE(yieldUntil([&] { return first.load() >= 0; }));

		const auto other = 1 - first.load();
		EXPECT_TRUE(emitter.remove(handles[other]));
		EXPECT_TRUE(observers[other].expired());
		EXPECT_FALSE(observers[first.load()].expired());

		release.store(true);
		emitting.join();
	}

	TEST(StatelessEmitterTest, StressEmitRemoveNoCallAfterRemove) {
		auto emitter = StatelessEventEmitter<TickEvent> {};
		constexpr int rounds = 2000;
		constexpr int emitters = 3;

		auto stop = std::atomic_bool { false };
		auto violations = std::atomic_int { 0 };
		auto inFlight = std::atomic_int { 0 };

		auto threads = std::vector<std::thread> {};
		for (int e = 0; e < emitters; ++e) {
			threads.emplace_back([&] { while (not stop.load()) { emitter.emit(TickEvent { 1uLL }); } });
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
			emitter.waitIdle(handle);
			dead->store(true);
		}

		stop.store(true);
		for (auto& t : threads) { t.join(); }

		EXPECT_EQ(violations.load(), 0);
		EXPECT_EQ(inFlight.load(), 0);
	}

	/* Stateful Emitter */

	TEST(StatefulEmitterTest, ListenerMayMutateEvent) {
		auto emitter = StatefulEventEmitter<CancelableEvent> {};
		(void)emitter.on([](ref<CancelableEvent> e_) { e_.value += 10; });

		auto event = CancelableEvent { 1 };
		emitter.emit(event);

		EXPECT_EQ(event.value, 11);
	}

	TEST(StatefulEmitterTest, CancelStopsPropagation) {
		auto emitter = StatefulEventEmitter<CancelableEvent> {};
		auto first = 0;
		auto second = 0;
		// unordered_map iteration order is unspecified: whichever runs first cancels, the other must not run.
		(void)emitter.on([&first](ref<CancelableEvent> e_) { ++first; e_.cancel(); });
		(void)emitter.on([&second](ref<CancelableEvent> e_) { ++second; e_.cancel(); });

		auto event = CancelableEvent {};
		emitter.emit(event);

		EXPECT_EQ(first + second, 1);
		EXPECT_TRUE(event.canceled());
	}

	TEST(StatefulEmitterTest, UncanceledEventReachesAllListeners) {
		auto emitter = StatefulEventEmitter<CancelableEvent> {};
		int calls = 0;
		(void)emitter.on([&calls](ref<CancelableEvent>) { ++calls; });
		(void)emitter.on([&calls](ref<CancelableEvent>) { ++calls; });

		auto event = CancelableEvent {};
		emitter.emit(&event);

		EXPECT_EQ(calls, 2);
		EXPECT_FALSE(event.canceled());
	}

	/* Global Emitter */

	TEST(GlobalEmitterTest, EmitWithoutListenersIsNoop) {
		auto emitter = GlobalEventEmitter {};
		EXPECT_NO_THROW(emitter.emit<TickEvent>(1uLL));
		auto event = CancelableEvent {};
		EXPECT_NO_THROW(emitter.emit(event));
	}

	TEST(GlobalEmitterTest, RemoveWithoutRegisteredTypeFails) {
		auto emitter = GlobalEventEmitter {};
		EXPECT_FALSE(emitter.remove<TickEvent>(1uLL));
	}

	TEST(GlobalEmitterTest, WaitIdleWithoutRegisteredTypeReturns) {
		auto emitter = GlobalEventEmitter {};
		emitter.waitIdle<TickEvent>(1uLL);
		emitter.waitIdle<CancelableEvent>(1uLL);
	}

	TEST(GlobalEmitterTest, WaitIdleWaitsForRunningCall) {
		expectGlobalWaitIdleWaits<TickEvent>([](ref<GlobalEventEmitter> emitter_) { emitter_.emit<TickEvent>(1uLL); });
	}

	TEST(GlobalEmitterTest, WaitIdleWaitsForRunningStatefulCall) {
		expectGlobalWaitIdleWaits<CancelableEvent>(
			[](ref<GlobalEventEmitter> emitter_) {
				auto event = CancelableEvent {};
				emitter_.emit(event);
			}
		);
	}

	TEST(GlobalEmitterTest, StatelessListenerReceivesConstructedEvent) {
		auto emitter = GlobalEventEmitter {};
		u64 seen = 0uLL;
		(void)emitter.on<TickEvent>([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		emitter.emit<TickEvent>(77uLL);

		EXPECT_EQ(seen, 77uLL);
	}

	TEST(GlobalEmitterTest, StatefulListenerCanCancel) {
		auto emitter = GlobalEventEmitter {};
		(void)emitter.on<CancelableEvent>([](ref<CancelableEvent> e_) { e_.cancel(); });

		auto event = CancelableEvent {};
		emitter.emit(event);

		EXPECT_TRUE(event.canceled());
	}

	TEST(GlobalEmitterTest, EventTypesAreIsolated) {
		auto emitter = GlobalEventEmitter {};
		auto tickCalls = 0;
		auto cancelCalls = 0;
		(void)emitter.on<TickEvent>([&tickCalls](cref<TickEvent>) { ++tickCalls; });
		(void)emitter.on<CancelableEvent>([&cancelCalls](ref<CancelableEvent>) { ++cancelCalls; });

		emitter.emit<TickEvent>(1uLL);

		EXPECT_EQ(tickCalls, 1);
		EXPECT_EQ(cancelCalls, 0);
	}

	TEST(GlobalEmitterTest, EmitViaPointerDispatchesByStaticType) {
		auto emitter = GlobalEventEmitter {};
		u64 seen = 0uLL;
		(void)emitter.on<TickEvent>([&seen](cref<TickEvent> e_) { seen = e_.tick; });

		const auto event = TickEvent { 5uLL };
		emitter.emit(const_cast<ptr<TickEvent>>(&event));

		EXPECT_EQ(seen, 5uLL);
	}

	TEST(GlobalEmitterTest, ConcurrentFirstOnAndEmit) {
		// Concurrent first-use of many event types races on the internal map; must not corrupt it.
		// The lookupOrCreate race-lost branch cannot be forced without a test hook in production code; this only hits it by chance.
		auto emitter = GlobalEventEmitter {};
		auto go = std::atomic_bool { false };
		auto seen = std::atomic<u64> { 0uLL };

		auto threads = std::vector<std::thread> {};
		for (int t = 0; t < 4; ++t) {
			threads.emplace_back([&] {
				while (not go.load()) { std::this_thread::yield(); }
				for (int i = 0; i < 2000; ++i) {
					if (i % 2 == 0) {
						const auto h = emitter.on<TickEvent>([&](cref<TickEvent>) { seen.fetch_add(1); });
						emitter.emit<TickEvent>(1uLL);
						(void)emitter.remove<TickEvent>(h);
					} else {
						auto event = CancelableEvent {};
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

	/**/

	namespace {
		void emitOne(ref<StatelessEventEmitter<TickEvent>> emitter_) {
			emitter_.emit(TickEvent { 1uLL });
		}

		void emitOne(ref<StatefulEventEmitter<CancelableEvent>> emitter_) {
			auto event = CancelableEvent {};
			emitter_.emit(event);
		}

		template <typename Event_, typename Emit_>
		void expectGlobalWaitIdleWaits(Emit_&& emit_) {
			auto emitter = GlobalEventEmitter {};
			auto entered = std::atomic_bool { false };
			auto release = std::atomic_bool { false };
			auto finished = std::atomic_bool { false };
			auto waitStarted = std::atomic_bool { false };

			const auto handle = emitter.on<Event_>(
				[&](auto&&) {
					entered.store(true);
					while (not release.load()) { std::this_thread::yield(); }
					finished.store(true);
				}
			);

			auto emitting = std::thread { [&] { emit_(emitter); } };
			ASSERT_TRUE(yieldUntil([&] { return entered.load(); }));

			auto finishedAtReturn = false;
			auto waiting = std::thread {
				[&] {
					(void)emitter.remove<Event_>(handle);
					waitStarted.store(true);
					emitter.waitIdle<Event_>(handle);
					finishedAtReturn = finished.load();
				}
			};

			// Residual window: see EmitterTest.WaitIdleWaitsForRunningCall.
			ASSERT_TRUE(yieldUntil([&] { return waitStarted.load(); }));
			release.store(true);
			waiting.join();
			emitting.join();

			EXPECT_TRUE(finishedAtReturn);
		}
	}
}
