#include "pch.h"

/**/

#include "ScheduleTestAccess.hpp"
#include "SpinUntil.hpp"
#include "TestCompScheduler.hpp"
#include "TestSchedulerEngine.hpp"

#ifdef WIN32
#include <Engine.Common/stdafx.h>
/**/
#include <processthreadsapi.h>
#endif

import Engine.Config;
import Engine.Config.Providers;
import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;
using namespace std::chrono_literals;

namespace hg::test {
	namespace {
		using task_ptr = non_owning_rptr<const task::TaskDelegate>;

		task_ptr makeTagged(const Lane lane_, const CacheGroup group_) {
			const auto task = makeTask(lane_);
			task->cacheGroup = group_;
			return task;
		}

		LanePolicyConfig helpAfter(const u32 micros_) {
			LanePolicyConfig config {};
			config.cacheGroupHelpMicros = micros_;
			return config;
		}

		LanePolicyConfig preferringCacheGroups() {
			LanePolicyConfig config {};
			config.preferCacheGroup = 1uL;
			return config;
		}

		ptr<engine::TestCompScheduler> testSchedulerOf(nmpt<engine::Scheduler> s_) {
			return static_cast<ptr<engine::TestCompScheduler>>(s_.get());
		}

		ptr<Schedule> scheduleOf(nmpt<engine::Scheduler> s_) {
			return testSchedulerOf(s_)->testGetSchedule();
		}

		void expectOneGroup(nmpt<engine::Scheduler> s_) {
			for (u32 slot = 0uL; slot < s_->getWorkerCount(); ++slot) {
				EXPECT_EQ(scheduleOf(s_)->cacheGroupOf(slot), CacheGroup::eFirst) << "slot " << slot;
			}
		}

		std::chrono::steady_clock::time_point steadyNow() {
			return std::chrono::steady_clock::now();
		}

		task_ptr popFrom(ref<Schedule> schedule_, const CacheGroup group_) {
			task_ptr out = nullptr;
			Lane lane {};
			return schedule_.pop(steadyNow(), out, lane, group_) ? out : nullptr;
		}

		std::thread helpThread(ref<Schedule> schedule_, ref<task_ptr> helped_, ref<std::atomic_bool> returned_) {
			return std::thread {
				[&schedule_, &helped_, &returned_] {
					helped_ = popFrom(schedule_, CacheGroup::eSecond);
					returned_.store(true);
				}
			};
		}

		void expectStillWaiting(ref<const std::atomic_bool> returned_) {
			// long enough to reach the wait; a slower machine has not returned either
			std::this_thread::sleep_for(50ms);
			EXPECT_FALSE(returned_.load());
		}

		void joinHelper(ref<Schedule> schedule_, ref<std::thread> helper_, ref<const std::atomic_bool> returned_) {
			const auto ended = spinUntil([&] { return returned_.load(); });
			EXPECT_TRUE(ended);
			if (not ended) {
				// a helper in its wait does not sleep on the word: it leaves once the owners' queue is empty
				while (popFrom(schedule_, CacheGroup::eFirst) != nullptr) {}
			}
			helper_.join();
		}

		std::thread parkThread(ref<Schedule> schedule_, const CacheGroup group_, ref<std::atomic_bool> returned_) {
			// read before the thread starts, so a wake that comes first still ends the park
			const auto seen = schedule_.epoch(group_);
			return std::thread {
				[&schedule_, &returned_, seen, group_] {
					schedule_.park(seen, group_);
					returned_.store(true);
				}
			};
		}
	}

	TEST(CacheGroups, OneGroupEqualsToday) {
		// with one group the tag of a task must not matter
		for (const auto tag : { CacheGroup::eInherit, CacheGroup::eSecond }) {
			SCOPED_TRACE(static_cast<u32>(tag));

			Schedule schedule;
			schedule.setup(4u, LanePolicyConfig {});

			const auto make = [tag](const Lane lane_) -> task_ptr { return makeTagged(lane_, tag); };
			const auto expectPop = [&schedule](const auto now_, const task_ptr task_, const Lane lane_) {
				task_ptr out = nullptr;
				Lane lane {};
				EXPECT_TRUE(schedule.pop(now_, out, lane));
				EXPECT_EQ(out, task_);
				EXPECT_EQ(lane, lane_);
			};
			const auto expectNoPop = [&schedule](const auto now_) {
				task_ptr out = nullptr;
				Lane lane {};
				EXPECT_FALSE(schedule.pop(now_, out, lane));
			};

			// t0 precedes both floors, t1 is past both; every call passes one of them, so the floors stay deterministic
			const auto t0 = ScheduleTestAccess::setupStamp(schedule);
			const auto t1 = t0 + 10s;

			EXPECT_EQ(schedule.queued(), 0uLL);
			EXPECT_EQ(schedule.reserve(), 1uL);
			EXPECT_EQ(schedule.epoch(), 0uL);
			EXPECT_EQ(schedule.wakeCalls(), 0uLL);
			EXPECT_FALSE(schedule.takeable(t0));
			EXPECT_EQ(schedule.parkTimeoutMillis(t0), parkForever);
			expectNoPop(t0);

			const auto b1 = make(Lane::eBackground);
			const auto b2 = make(Lane::eBackground);
			const auto i1 = make(Lane::eInteractive);
			const auto i2 = make(Lane::eInteractive);
			const auto f1 = make(Lane::eFrame);
			const auto f2 = make(Lane::eFrame);
			for (const auto entry : { b1, b2, i1, i2, f1, f2 }) {
				ASSERT_TRUE(schedule.push(entry));
			}

			EXPECT_EQ(schedule.queued(), 6uLL);
			EXPECT_EQ(schedule.queued(Lane::eFrame), 2uLL);
			EXPECT_EQ(schedule.queued(Lane::eInteractive), 2uLL);
			EXPECT_EQ(schedule.queued(Lane::eBackground), 2uLL);
			EXPECT_EQ(schedule.epoch(), 6uL);
			EXPECT_EQ(schedule.wakeCalls(), 6uLL);
			EXPECT_TRUE(schedule.takeable(t0));
			EXPECT_EQ(schedule.parkTimeoutMillis(t0), 0uL);

			// Frame first, then one floor turn per lower lane, then Frame again; the late Frame pop raises the reserve
			expectPop(t0, f1, Lane::eFrame);
			expectPop(t1, i1, Lane::eInteractive);
			expectPop(t1, b1, Lane::eBackground);
			expectPop(t1, f2, Lane::eFrame);
			EXPECT_EQ(schedule.reserve(), 2uL);

			// two lower running fill the cap of 4 - 2
			expectNoPop(t1);
			EXPECT_EQ(schedule.queued(), 2uLL);
			EXPECT_FALSE(schedule.takeable(t1));
			EXPECT_EQ(schedule.parkTimeoutMillis(t1), 8uL);
			schedule.cascade(t1);
			EXPECT_EQ(schedule.wakeCalls(), 6uLL);
			schedule.wakeAfterSubmit(3u);
			EXPECT_EQ(schedule.wakeCalls(), 9uLL);

			schedule.leave(Lane::eInteractive);
			EXPECT_TRUE(schedule.takeable(t1));
			schedule.cascade(t1);
			EXPECT_EQ(schedule.wakeCalls(), 11uLL);
			expectPop(t1, i2, Lane::eInteractive);

			schedule.leave(Lane::eInteractive);
			schedule.leave(Lane::eBackground);
			schedule.leave(Lane::eFrame);
			schedule.leave(Lane::eFrame);
			EXPECT_EQ(schedule.parkTimeoutMillis(t1), 100uL);

			// the peak of 2 stays in the window for 8 rolls; the 9th lowers the reserve and wakes for the queued task
			for (u32 i = 0u; i < reserveWindowFrames; ++i) {
				schedule.rollFrame();
			}
			EXPECT_EQ(schedule.reserve(), 2uL);
			EXPECT_EQ(schedule.wakeCalls(), 11uLL);
			EXPECT_EQ(schedule.epoch(), 6uL);
			schedule.rollFrame();
			EXPECT_EQ(schedule.reserve(), 1uL);
			EXPECT_EQ(schedule.wakeCalls(), 12uLL);
			EXPECT_EQ(schedule.epoch(), 7uL);

			schedule.resetReserve();
			EXPECT_EQ(schedule.reserve(), 1uL);
			EXPECT_EQ(schedule.wakeCalls(), 13uLL);
			EXPECT_EQ(schedule.epoch(), 8uL);

			expectPop(t1, b2, Lane::eBackground);
			schedule.leave(Lane::eBackground);

			EXPECT_EQ(schedule.queued(), 0uLL);
			EXPECT_EQ(schedule.parkTimeoutMillis(t1), parkForever);
			expectNoPop(t1);

			schedule.wakeAll();
			EXPECT_EQ(schedule.epoch(), 9uL);
			EXPECT_EQ(schedule.wakeCalls(), 13uLL);
		}
	}

	TEST(CacheGroups, OwnQueueComesFirst) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);

		const auto first = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		const auto second = makeTagged(Lane::eFrame, CacheGroup::eSecond);
		ASSERT_TRUE(schedule.push(first));
		ASSERT_TRUE(schedule.push(second));

		EXPECT_EQ(schedule.queued(Lane::eFrame), 2uLL);
		EXPECT_EQ(popFrom(schedule, CacheGroup::eSecond), second);
		EXPECT_EQ(popFrom(schedule, CacheGroup::eFirst), first);
	}

	TEST(CacheGroups, HelperWaitsForTheOwners) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(60'000'000u), 4u);
		const auto task = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(task));

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);
		expectStillWaiting(returned);
		EXPECT_EQ(popFrom(schedule, CacheGroup::eFirst), task);

		joinHelper(schedule, helper, returned);
		EXPECT_EQ(helped, nullptr);
	}

	TEST(CacheGroups, HelpsAtOnceWhenOwnersAreTooFew) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(60'000'000u), 4u);
		const auto first = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(first));
		for (u32 n = 0u; n < 4u; ++n) {
			ASSERT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
		}

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);

		joinHelper(schedule, helper, returned);
		EXPECT_EQ(helped, first);
	}

	TEST(CacheGroups, HelpEndsWhenWorkOutgrowsOwners) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(60'000'000u), 4u);
		const auto first = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(first));

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);
		expectStillWaiting(returned);
		for (u32 n = 0u; n < 4u; ++n) {
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
		}

		joinHelper(schedule, helper, returned);
		EXPECT_EQ(helped, first);
	}

	TEST(CacheGroups, HelpWaitEnds) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(1u), 4u);
		const auto task = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(task));

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);

		joinHelper(schedule, helper, returned);
		EXPECT_EQ(helped, task);
	}

	TEST(CacheGroups, HelpWaitZeroNeverWaits) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(0u), 4u);
		const auto task = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(task));
		const auto wakes = schedule.wakeCalls();

		// a helper that waits wakes the owners first
		EXPECT_EQ(popFrom(schedule, CacheGroup::eSecond), task);
		EXPECT_EQ(schedule.wakeCalls(), wakes);
	}

	TEST(CacheGroups, HelpWaitEndsWhenOwnWorkArrives) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(60'000'000u), 4u);
		const auto theirs = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		ASSERT_TRUE(schedule.push(theirs));

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);
		expectStillWaiting(returned);
		const auto own = makeTagged(Lane::eFrame, CacheGroup::eSecond);
		EXPECT_TRUE(schedule.push(own));

		joinHelper(schedule, helper, returned);
		// a push counts before it inserts: the helper may still find its own queue empty and take the other task
		if (helped == own) {
			EXPECT_EQ(popFrom(schedule, CacheGroup::eFirst), theirs);

		} else {
			EXPECT_EQ(helped, theirs);
			EXPECT_EQ(popFrom(schedule, CacheGroup::eSecond), own);
		}
	}

	TEST(CacheGroups, WaitingHelperWakesTheOwners) {
		Schedule schedule {};
		schedule.setup(8u, helpAfter(60'000'000u), 4u);

		std::atomic_bool ownerWoken { false };
		auto owner = parkThread(schedule, CacheGroup::eFirst, ownerWoken);
		EXPECT_TRUE(spinUntil([&] { return ScheduleTestAccess::parked(schedule, CacheGroup::eFirst) == 1u; }));
		expectStillWaiting(ownerWoken);

		const auto task = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		EXPECT_TRUE(schedule.push(task, false));

		std::atomic_bool returned { false };
		task_ptr helped = nullptr;
		auto helper = helpThread(schedule, helped, returned);

		const auto woken = spinUntil([&] { return ownerWoken.load(); });
		EXPECT_TRUE(woken);
		if (not woken) {
			schedule.wakeAll();
		}
		owner.join();
		EXPECT_EQ(popFrom(schedule, CacheGroup::eFirst), task);

		joinHelper(schedule, helper, returned);
		EXPECT_EQ(helped, nullptr);
	}

	TEST(CacheGroups, WakeFallsBackToTheOtherGroup) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);

		std::atomic_bool returned { false };
		auto waiter = parkThread(schedule, CacheGroup::eSecond, returned);
		EXPECT_TRUE(spinUntil([&] { return ScheduleTestAccess::parked(schedule, CacheGroup::eSecond) == 1u; }));

		schedule.wakeOne(0uLL);

		const auto woken = spinUntil([&] { return returned.load(); });
		EXPECT_TRUE(woken);
		if (not woken) {
			schedule.wakeAll();
		}
		waiter.join();
	}

	TEST(CacheGroups, WakeAllReachesBothGroups) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);

		std::atomic_bool first { false };
		std::atomic_bool second { false };
		auto firstWaiter = parkThread(schedule, CacheGroup::eFirst, first);
		auto secondWaiter = parkThread(schedule, CacheGroup::eSecond, second);
		EXPECT_TRUE(
			spinUntil(
				[&] {
					return ScheduleTestAccess::parked(schedule, CacheGroup::eFirst) == 1u &&
						ScheduleTestAccess::parked(schedule, CacheGroup::eSecond) == 1u;
				}
			)
		);

		schedule.wakeAll();

		const auto woken = spinUntil([&] { return first.load() && second.load(); });
		EXPECT_TRUE(woken);
		if (not woken) {
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eSecond)));
		}
		firstWaiter.join();
		secondWaiter.join();
	}

	TEST(CacheGroups, WakeAlsoCallsTheOtherGroupForASurplus) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);
		ScheduleTestAccess::countParked(schedule, CacheGroup::eFirst);
		for (u32 n = 0u; n < 4u; ++n) {
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eFrame);
		}

		schedule.wakeOne(0uLL);
		EXPECT_EQ(schedule.epoch(CacheGroup::eSecond), 0uL);

		ScheduleTestAccess::countWithoutInsert(schedule, Lane::eFrame);
		schedule.wakeOne(0uLL);
		EXPECT_EQ(schedule.epoch(CacheGroup::eSecond), 1uL);
	}

	TEST(CacheGroups, LowerLaneWakeAlsoCallsTheFirstGroupForASurplus) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);
		ScheduleTestAccess::countParked(schedule, CacheGroup::eSecond);
		for (u32 n = 0u; n < 2u; ++n) {
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eInteractive);
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);
		}

		schedule.wakeOne(1uLL);
		EXPECT_EQ(schedule.epoch(CacheGroup::eFirst), 0uL);

		ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);
		schedule.wakeOne(1uLL);
		EXPECT_EQ(schedule.epoch(CacheGroup::eFirst), 1uL);
	}

	TEST(CacheGroups, ResetReserveWakesTheSecondGroup) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);
		ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);

		schedule.resetReserve();
		EXPECT_EQ(schedule.epoch(CacheGroup::eSecond), 1uL);
	}

	TEST(CacheGroups, LoweredReserveWakesTheSecondGroup) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);
		ASSERT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
		ASSERT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
		ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);
		for (u32 n = 0u; n < reserveWindowFrames; ++n) {
			schedule.rollFrame();
		}
		EXPECT_EQ(schedule.reserve(), 2uL);
		const auto seen = schedule.epoch(CacheGroup::eSecond);

		schedule.rollFrame();
		EXPECT_EQ(schedule.reserve(), 1uL);
		EXPECT_EQ(schedule.epoch(CacheGroup::eSecond), seen + 1uL);
	}

	TEST(CacheGroups, CountsIdleWorkersPerGroup) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);
		ASSERT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eSecond)));
		ASSERT_NE(popFrom(schedule, CacheGroup::eSecond), nullptr);

		schedule.cascade(steadyNow(), CacheGroup::eSecond);
		EXPECT_EQ(ScheduleTestAccess::idle(schedule, CacheGroup::eFirst), 4u);
		EXPECT_EQ(ScheduleTestAccess::idle(schedule, CacheGroup::eSecond), 3u);

		schedule.leave(Lane::eFrame, CacheGroup::eSecond);
		EXPECT_EQ(ScheduleTestAccess::idle(schedule, CacheGroup::eSecond), 4u);
	}

	TEST(CacheGroups, LastLookSeesTheOtherGroupAndLowerWork) {
		{
			Schedule schedule {};
			schedule.setup(8u, LanePolicyConfig {}, 4u);
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eFrame, CacheGroup::eSecond);
			EXPECT_EQ(schedule.parkTimeoutMillis(ScheduleTestAccess::setupStamp(schedule)), 0uL);
		}
		{
			Schedule schedule {};
			schedule.setup(8u, LanePolicyConfig {}, 4u);
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);
			EXPECT_EQ(schedule.parkTimeoutMillis(ScheduleTestAccess::setupStamp(schedule)), 0uL);
		}
		{
			Schedule schedule {};
			schedule.setup(8u, LanePolicyConfig {});
			ScheduleTestAccess::countWithoutInsert(schedule, Lane::eBackground);
			EXPECT_GT(schedule.parkTimeoutMillis(ScheduleTestAccess::setupStamp(schedule)), 0uL);
		}
		{
			// a cap of one, filled, with no floor due
			LanePolicyConfig config {};
			config.reserve = 7u;
			Schedule schedule {};
			schedule.setup(8u, config, 4u);
			ASSERT_TRUE(schedule.push(makeTask(Lane::eBackground)));
			ASSERT_TRUE(schedule.push(makeTask(Lane::eBackground)));
			const auto stamp = ScheduleTestAccess::setupStamp(schedule);
			ASSERT_NE(popAt(schedule, stamp), nullptr);
			EXPECT_GT(schedule.parkTimeoutMillis(stamp), 0uL);
		}
	}

	TEST(CacheGroups, PromotedTaskKeepsItsGroup) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);

		const auto queuedFirst = makeTagged(Lane::eFrame, CacheGroup::eFirst);
		const auto task = makeTagged(Lane::eBackground, CacheGroup::eSecond);
		auto cell = Arci<BoostCell>::create();
		cell->task.store(task);
		ASSERT_TRUE(schedule.push(queuedFirst));
		ASSERT_TRUE(schedule.pushBoostable(task, cell.get()));

		ASSERT_TRUE(schedule.promote(task, Lane::eFrame, cell.get()));

		EXPECT_EQ(popFrom(schedule, CacheGroup::eSecond), task);
		EXPECT_EQ(popFrom(schedule, CacheGroup::eFirst), queuedFirst);
	}

	TEST(CacheGroups, RunningTaskPassesItsGroupOn) {
		Schedule schedule {};
		schedule.setup(8u, LanePolicyConfig {}, 4u);

		const auto fromPlainThread = makeTask(Lane::eFrame);
		ASSERT_TRUE(schedule.push(fromPlainThread));
		EXPECT_EQ(fromPlainThread->cacheGroup, CacheGroup::eFirst);

		const auto child = makeTask(Lane::eFrame);
		std::atomic_bool done { false };
		SchedulerModule::structuredRuntimeTest(
			2u,
			[&](nmpt<engine::Scheduler> s_) {
				const auto parent = task::make_task(
					[&] {
						// an explicit group wins over the running task's
						EXPECT_EQ(resolveCacheGroup(CacheGroup::eFirst), CacheGroup::eFirst);
						EXPECT_EQ(resolveCacheGroup(CacheGroup::eSecond), CacheGroup::eSecond);
						EXPECT_TRUE(schedule.push(child));
						done.store(true);
					},
					Lane::eFrame
				);
				parent->cacheGroup = CacheGroup::eSecond;
				static_cast<ptr<engine::TestCompScheduler>>(s_.get())->testGetSchedule()->push(parent);
				EXPECT_TRUE(spinUntil([&] { return done.load(); }));
			}
		);
		EXPECT_EQ(child->cacheGroup, CacheGroup::eSecond);
	}

	TEST(CacheGroups, StressTwoGroupsDrainEveryBurst) {
		constexpr u32 rounds = 50u;
		constexpr u32 perRound = 100u;
		constexpr u32 pushers = 2u;
		constexpr u32 followUps = 20u;

		Schedule schedule {};
		schedule.setup(4u, LanePolicyConfig {}, 2u);

		std::atomic<u32> done { 0u };
		std::atomic_bool stop { false };
		std::atomic<u32> budget { 0u };
		std::atomic<u32> exited { 0u };
		const auto work = [&](const CacheGroup group_) {
			thread::self::markWorker(true);
			while (true) {
				const auto epoch = schedule.epoch(group_);
				if (stop.load()) {
					break;
				}

				task_ptr out = nullptr;
				Lane lane {};
				if (schedule.pop(steadyNow(), out, lane, group_)) {
					schedule.cascade(steadyNow(), group_);
					auto left = budget.load();
					while (left != 0u && not budget.compare_exchange_weak(left, left - 1u)) {}
					if (left != 0u) {
						const auto next = static_cast<Lane>(left % 3u);
						EXPECT_TRUE(schedule.push(makeTagged(next, CacheGroup::eFirst)));
						EXPECT_TRUE(schedule.push(makeTagged(next, CacheGroup::eSecond)));
					}
					done.fetch_add(1u);
					schedule.leave(lane, group_);

				} else {
					schedule.park(epoch, group_);
				}
			}
			exited.fetch_add(1u);
		};

		std::array<std::thread, 4> workers {};
		for (u32 n = 0u; n < workers.size(); ++n) {
			workers[n] = std::thread { work, n < 2u ? CacheGroup::eFirst : CacheGroup::eSecond };
		}

		u32 expected = 0u;
		const auto expectDone = [&](const u32 round_) {
			const auto drained = spinUntil([&] { return done.load() == expected; });
			EXPECT_TRUE(drained) << "round " << round_ << ", done " << done.load() << " of " << expected;
			return drained;
		};
		for (u32 round = 0u; round < rounds; ++round) {
			const auto burst = [&schedule] {
				for (u32 n = 0u; n < perRound; ++n) {
					const auto lane = static_cast<Lane>(n % 3u);
					const auto group = n % 2u == 0u ? CacheGroup::eFirst : CacheGroup::eSecond;
					EXPECT_TRUE(schedule.push(makeTagged(lane, group)));
				}
			};
			std::thread left { burst };
			std::thread right { burst };
			left.join();
			right.join();

			expected += perRound * pushers;
			if (not expectDone(round)) {
				break;
			}

			// one seed into drained queues, so workers push into empty ones
			budget.store(followUps);
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
			expected += 1u + 2u * followUps;
			if (not expectDone(round)) {
				break;
			}
		}

		stop.store(true);
		schedule.wakeAll();
		const auto ended = spinUntil([&] { return exited.load() == workers.size(); });
		EXPECT_TRUE(ended);
		for (u32 n = 0u; not ended && n < workers.size(); ++n) {
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eFirst)));
			EXPECT_TRUE(schedule.push(makeTagged(Lane::eFrame, CacheGroup::eSecond)));
		}
		for (auto& worker : workers) {
			worker.join();
		}

		for (const auto group : { CacheGroup::eFirst, CacheGroup::eSecond }) {
			EXPECT_EQ(ScheduleTestAccess::parked(schedule, group), 0u);
			EXPECT_EQ(ScheduleTestAccess::idle(schedule, group), 2u);
		}
	}

	TEST(CacheGroups, OnByDefault) {
		EXPECT_EQ(LanePolicyConfig {}.preferCacheGroup, 1uL);
	}

	TEST(CacheGroups, OffMeansOneGroupAndNoTopologyQuery) {
		auto config = LanePolicyConfig {};
		config.preferCacheGroup = 0uL;
		SchedulerModule::structuredRuntimeTest(
			8u,
			config,
			[](nmpt<engine::Scheduler> s_) {
				expectOneGroup(s_);
				EXPECT_EQ(testSchedulerOf(s_)->testGetTopologyQueries(), 0u);
			},
			SchedulerModule::twoFakeCacheGroups()
		);
	}

	TEST(CacheGroups, ConfigValuesReachTheirFields) {
		using property = engine::cfg::SchedulerConfigProperty;

		auto config = engine::Config {};
		const auto& registered = config.registerProvider(make_uptr<engine::cfg::ProjectProvider>());
		const auto provider = query_provider_id(registered);
		EXPECT_TRUE(config.init(property::ePreferCacheGroup, 1u, provider).has_value());
		EXPECT_TRUE(config.init(property::eCacheGroupMinWorkers, 7u, provider).has_value());
		EXPECT_TRUE(config.init(property::eCacheGroupHelpWait, 90u, provider).has_value());

		const auto lanes = LanePolicyConfig::fromConfig(config);
		EXPECT_EQ(lanes.preferCacheGroup, 1u);
		EXPECT_EQ(lanes.cacheGroupMinWorkers, 7u);
		EXPECT_EQ(lanes.cacheGroupHelpMicros, 90u);
	}

	#ifdef WIN32
	TEST(CacheGroups, WorkersGetTheCpuSetsOfTheirGroup) {
		constexpr auto workers = 8u;
		const auto ids = SchedulerModule::twoFakeCacheGroups().groups[0];
		if (ids.size() < 2uz) {
			GTEST_SKIP() << "Needs two logical processors.";
		}

		const auto half = ids.begin() + static_cast<std::ptrdiff_t>(ids.size() / 2uz);
		auto topology = thread::CacheTopology {};
		topology.groups.emplace_back(Vector<u32>(half, ids.end()));
		topology.groups.emplace_back(Vector<u32>(ids.begin(), half));

		SchedulerModule::structuredRuntimeTest(
			workers,
			preferringCacheGroups(),
			[&](nmpt<engine::Scheduler> s_) {
				std::array<Vector<u32>, workers> seen {};
				std::atomic<u32> arrived { 0u };
				std::atomic<u32> done { 0u };

				for (u32 i = 0u; i < workers; ++i) {
					s_->execResolved(
						task::make_task(
							[&] {
								auto selected = std::array<ULONG, 1024> {};
								auto count = ULONG { 0uL };
								if (::GetThreadSelectedCpuSets(
									::GetCurrentThread(),
									selected.data(),
									static_cast<ULONG>(selected.size()),
									&count
								)) {
									seen[thread::self::workerSlot()].assign(selected.begin(), selected.begin() + count);
								}

								// holds this worker, so that each task runs on another one
								arrived.fetch_add(1u);
								while (arrived.load() != workers) {
									std::this_thread::yield();
								}
								done.fetch_add(1u);
							},
							Lane::eFrame
						)
					);
				}
				waitOrExit([&] { return done.load() == workers; }, std::chrono::seconds { 60 });

				for (u32 slot = 0u; slot < workers; ++slot) {
					auto expected = topology.groups[static_cast<u64>(scheduleOf(s_)->cacheGroupOf(slot))];
					std::ranges::sort(expected);
					std::ranges::sort(seen[slot]);
					EXPECT_EQ(seen[slot], expected) << "slot " << slot;
				}
			},
			topology
		);
	}
	#endif

	TEST(CacheGroups, TooFewWorkersIsOneGroup) {
		SchedulerModule::structuredRuntimeTest(
			7u,
			preferringCacheGroups(),
			[](nmpt<engine::Scheduler> s_) { expectOneGroup(s_); },
			SchedulerModule::twoFakeCacheGroups()
		);
	}

	TEST(CacheGroups, ChildrenRunWithTheirParentsGroup) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			preferringCacheGroups(),
			[](nmpt<engine::Scheduler> s_) {
				EXPECT_EQ(scheduleOf(s_)->cacheGroupOf(7uL), CacheGroup::eSecond);

				std::atomic<u32> ran { 0u };
				std::atomic<u32> away { 0u };
				const auto record = [&] {
					away.fetch_add(resolveCacheGroup(CacheGroup::eInherit) == CacheGroup::eSecond ? 1u : 0u);
					ran.fetch_add(1u);
				};

				auto root = task::make_task(
					[&] {
						for (u32 i = 0u; i < 100u; ++i) {
							s_->exec(
								task::make_task(
									[&] {
										s_->exec(task::make_task(record));
										record();
									}
								)
							);
						}
						record();
					},
					Lane::eFrame
				);
				root->cacheGroup = CacheGroup::eSecond;
				s_->execResolved(std::move(root));

				waitOrExit([&] { return ran.load() == 201u; }, std::chrono::seconds { 60 });
				EXPECT_EQ(away.load(), 201u);
			},
			SchedulerModule::twoFakeCacheGroups()
		);
	}

	TEST(CacheGroups, StressBurstsWithParking) {
		SchedulerModule::structuredRuntimeTest(
			8u,
			preferringCacheGroups(),
			[](nmpt<engine::Scheduler> s_) {
				EXPECT_EQ(scheduleOf(s_)->cacheGroupOf(7uL), CacheGroup::eSecond);

				std::atomic<u32> count { 0u };
				const auto burst = [&] {
					for (u32 i = 0; i < 5'000u; ++i) {
						auto work = task::make_task(
							[&] { count.fetch_add(1u, std::memory_order::relaxed); },
							i % 4u == 3u ? Lane::eBackground : Lane::eFrame
						);
						work->cacheGroup = i % 2u == 0u ? CacheGroup::eFirst : CacheGroup::eSecond;
						s_->execResolved(std::move(work));
					}
				};

				for (u32 round = 0; round < 50u; ++round) {
					count.store(0u);
					std::thread a { burst };
					std::thread b { burst };
					a.join();
					b.join();
					waitOrExit([&] { return count.load() == 10'000u; }, std::chrono::seconds { 60 });
					std::this_thread::sleep_for(5ms);
				}
			},
			SchedulerModule::twoFakeCacheGroups()
		);
	}
}
