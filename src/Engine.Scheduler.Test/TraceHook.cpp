#include "pch.h"

/**/

#include "SpinUntil.hpp"

import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;

namespace hg::test {
	namespace {
		struct ExposedPool final :
			fiber::FiberPool {
			using FiberPool::acquireNew;
		};

		struct Entry {
			std::atomic<ptr<fiber::Fiber>> fiber { nullptr };
			SwitchEvent event {};
			ParkNode::State state {};
		};

		constexpr u32 capacity = 512;
		Entry log[capacity];
		std::atomic<u32> logged { 0 };

		void record(const SwitchEvent event_, const ptr<fiber::Fiber> fiber_) {
			const auto at = logged.fetch_add(1);
			if (at < capacity) {
				log[at].event = event_;
				log[at].state = fiber_->parkNode.state.load();
				log[at].fiber.store(fiber_);
			}
		}

		struct HookGuard {
			~HookGuard() { traceSwitchHook.store(nullptr); }
		};

		bool sawEvent(const ptr<fiber::Fiber> fiber_, const SwitchEvent event_) {
			for (u32 i = 0; i < std::min(logged.load(), capacity); ++i) {
				if (log[i].fiber.load() == fiber_ && log[i].event == event_) { return true; }
			}
			return false;
		}
	}

	TEST(TraceHook, TrackIdsUniqueAndNeverReused) {
		ExposedPool pool;
		auto* const a = pool.acquireNew();
		auto* const b = pool.acquireNew();
		ASSERT_NE(a, nullptr);
		ASSERT_NE(b, nullptr);
		const auto first = a->traceTrack;
		a->destroy();
		delete a;
		auto* const c = pool.acquireNew();
		ASSERT_NE(c, nullptr);

		EXPECT_NE(first, 0u);
		EXPECT_NE(b->traceTrack, 0u);
		EXPECT_NE(c->traceTrack, 0u);
		EXPECT_NE(first, b->traceTrack);
		EXPECT_NE(c->traceTrack, first);
		EXPECT_NE(c->traceTrack, b->traceTrack);

		for (auto* f : { b, c }) {
			f->destroy();
			delete f;
		}
	}

	TEST(TraceHook, HookSeesParkBeforeSwitch) {
		SchedulerModule::structuredRuntimeTest(
			[](nmpt<engine::Scheduler> s_) {
				logged = 0;
				std::atomic<ptr<fiber::Fiber>> parked { nullptr };
				std::atomic_flag done {};
				const HookGuard guard;
				traceSwitchHook.store(&record);
				s_->exec(
					task::make_task(
						[&] {
							auto& n = currentParkNode();
							n.state = ParkNode::State::eArmed;
							parked = fiber::self::current();
							parked.notify_one();
							park(n);
							done.test_and_set();
							done.notify_one();
						}
					)
				);
				parked.wait(nullptr);
				ASSERT_NE(parked.load(), nullptr);
				// Wait until the worker has switched the fiber out (state moved to eParked) before waking it.
				ASSERT_TRUE(spinUntil([&] { return parked.load()->parkNode.state.load() == ParkNode::State::eParked; }));
				unpark(parked.load()->parkNode);
				ASSERT_TRUE(spinUntil([&] { return done.test(); }));
				// the final switch-out is logged after the task body returned
				ASSERT_TRUE(spinUntil([&] { return sawEvent(parked.load(), SwitchEvent::eSuspendDone); }));
				traceSwitchHook.store(nullptr);
				ASSERT_TRUE(done.test());

				Vector<SwitchEvent> seen;
				bool finished = false;
				ParkNode::State stateAtPark {};
				for (u32 i = 0; i < std::min(logged.load(), capacity); ++i) {
					if (finished || log[i].fiber.load() != parked.load()) {
						continue;
					}

					seen.push_back(log[i].event);
					finished = log[i].event == SwitchEvent::eSuspendDone;
					if (log[i].event == SwitchEvent::eSuspendPark) {
						stateAtPark = log[i].state;
					}
				}

				const Vector<SwitchEvent> expected {
					SwitchEvent::eResume, SwitchEvent::eSuspendPark, SwitchEvent::eResume, SwitchEvent::eSuspendDone
				};
				EXPECT_EQ(seen, expected);
				// Hook ran before the worker's park handshake (eParked is set only after the switch).
				EXPECT_EQ(stateAtPark, ParkNode::State::eArmed);
			}
		);
	}

	TEST(TraceHook, HookNullNoCalls) {
		EXPECT_EQ(traceSwitchHook.load(), nullptr);
		SchedulerModule::structuredRuntimeTest(
			[](nmpt<engine::Scheduler> s_) {
				logged = 0;
				std::atomic_flag done {};
				s_->exec(
					task::make_task(
						[&] {
							fiber::self::yield();
							done.test_and_set();
							done.notify_one();
						}
					)
				);
				ASSERT_TRUE(spinUntil([&] { return done.test(); }));
				EXPECT_TRUE(done.test());
				EXPECT_EQ(logged.load(), 0u);
			}
		);
	}

	TEST(TraceHook, HookSeesYield) {
		SchedulerModule::structuredRuntimeTest(
			[](nmpt<engine::Scheduler> s_) {
				logged = 0;
				std::atomic<ptr<fiber::Fiber>> yielder { nullptr };
				std::atomic_flag done {};
				const HookGuard guard;
				traceSwitchHook.store(&record);
				s_->exec(
					task::make_task(
						[&] {
							yielder = fiber::self::current();
							fiber::self::yield();
							done.test_and_set();
							done.notify_one();
						}
					)
				);
				ASSERT_TRUE(spinUntil([&] { return done.test(); }));
				traceSwitchHook.store(nullptr);
				ASSERT_NE(yielder.load(), nullptr);
				EXPECT_TRUE(sawEvent(yielder.load(), SwitchEvent::eSuspendYield));
			}
		);
	}
}
