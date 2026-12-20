#include "pch.h"

/**/

#include "SpinUntil.hpp"

import Engine.Async;
import Engine.Common;
import Engine.Scheduler;
import std;

using namespace hg::engine::scheduler;
using namespace hg;

namespace SchedulerModule {
	TEST(WorkerSlot, DenseAndStablePerThread) {
		structuredRuntimeTest(
			4u,
			[](nmpt<engine::Scheduler> s_) {
				constexpr auto workerCount = 4u;
				constexpr auto taskCount = 512u;

				auto mtx = concurrent::SpinMutex {};
				auto seen = Vector<std::pair<thread::thread_id, u32>> {};

				/**
				 * Rendezvous: a spinning task holds its worker, so the first records come from distinct workers.
				 */
				auto rendezvous = JoinCounter { workerCount };
				for (auto i = 0u; i < workerCount; ++i) {
					s_->exec(
						task::make_task(
							[&] {
								withLock(mtx, [&] { seen.push_back({ thread::self::getId(), thread::self::workerSlot() }); });
								::hg::test::spinUntil([&] { return withLock(mtx, [&] { return seen.size() >= workerCount; }); });
								rendezvous.done();
							}
						)
					);
				}
				rendezvous.wait();

				auto slots = DenseSet<u32> {};
				auto ids = DenseSet<thread::thread_id> {};
				for (const auto& [id, slot] : seen) {
					slots.insert(slot);
					ids.insert(id);
				}
				EXPECT_EQ(seen.size(), workerCount);
				EXPECT_EQ(slots.size(), workerCount);
				EXPECT_EQ(ids.size(), workerCount);
				for (auto slot = 0u; slot < workerCount; ++slot) {
					EXPECT_TRUE(slots.contains(slot));
				}

				/**
				 * Stability: every observation of a thread maps to the same slot and vice versa.
				 */
				auto counter = JoinCounter { taskCount };
				for (auto i = 0u; i < taskCount; ++i) {
					s_->exec(
						task::make_task(
							[&] {
								const auto id = thread::self::getId();
								const auto slot = thread::self::workerSlot();
								withLock(mtx, [&] { seen.push_back({ id, slot }); });
								counter.done();
							}
						)
					);
				}
				counter.wait();

				auto slotOfThread = DenseMap<thread::thread_id, u32> {};
				auto threadOfSlot = DenseMap<u32, thread::thread_id> {};
				for (const auto& [id, slot] : seen) {
					EXPECT_LT(slot, workerCount);
					EXPECT_EQ(slotOfThread.try_emplace(id, slot).first->second, slot);
					EXPECT_EQ(threadOfSlot.try_emplace(slot, id).first->second, id);
				}

				EXPECT_EQ(thread::self::workerSlot(), thread::noWorkerSlot);
			}
		);
	}
}
