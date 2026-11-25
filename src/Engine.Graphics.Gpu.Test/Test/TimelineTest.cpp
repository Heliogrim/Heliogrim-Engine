#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Scheduler;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	inline constexpr static auto testDeadline = std::chrono::seconds { 5 };

	template <typename Fn_>
	struct ScopeExit {
		Fn_ fn;

		~ScopeExit() {
			fn();
		}
	};

	/**
	 * @details Fiber runtime on the headless engine; waits in tests are bounded so a lost wakeup fails instead of hanging.
	 */
	class Timeline :
		public GpuTest {
	protected:
		// Own registry: the engine's refuses root removal while its core modules live.
		engine::core::Modules _modules;
		uptr<engine::Scheduler> _scheduler;

		void SetUp() override {
			GpuTest::SetUp();
			_scheduler = make_uptr<engine::CompScheduler>();
			_modules.addRootModule(*_scheduler);
			_scheduler->setup(2uL, engine::Scheduler::default_worker_reserve, {});
		}

		void TearDown() override {
			_modules.removeRootModule(*_scheduler);
			_scheduler.reset();
			GpuTest::TearDown();
		}

		void onFiber(mref<std::function<void()>> fn_) {
			++_spawned;
			_scheduler->exec(
				engine::scheduler::task::make_task(
					[this, fn = std::move(fn_)] {
						fn();
						++_finished;
					}
				)
			);
		}

		/**
		 * @details Declare after every local a fiber references: on any return, also a failed ASSERT, it releases
		 *	all waiters, lets the fibers finish and drains the GPU before those locals and the timeline go away.
		 */
		[[nodiscard]] auto drainOnExit(ref<driver::vk::VkTimeline> timeline_) {
			return ScopeExit {
				[this, &timeline_] {
					timeline_.shutdown();
					EXPECT_TRUE(eventually(_finished, _spawned.load()));
					releasePending();
				}
			};
		}

		[[nodiscard]] static bool eventually(ref<const std::atomic<u32>> count_, const u32 expected_) {
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			while (count_.load() < expected_) {
				if (std::chrono::steady_clock::now() > deadline) {
					return false;
				}

				std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
			}

			return true;
		}

		// Submits an empty command buffer that signals `value_` on the timeline.
		void signalOnGpu(ref<driver::vk::VkTimeline> timeline_, const u64 value_) {
			const auto queue = device()->graphicsQueue();
			auto cmd = queue->pool()->make();
			cmd.begin();
			cmd.end();

			const auto infos = std::array { vk::CommandBufferSubmitInfo { cmd.vkCommandBuffer() } };
			const auto signals = std::array {
				vk::SemaphoreSubmitInfo { timeline_.semaphore(), value_, vk::PipelineStageFlagBits2::eAllCommands }
			};
			driver::vk::submit2(queue->vkQueue(), infos, {}, signals);
			_pending.push_back(std::move(cmd));
		}

		void releasePending() {
			device()->graphicsQueue()->vkQueue().waitIdle();
			for (auto& cmd : _pending) {
				cmd.release();
			}

			_pending.clear();
		}

	private:
		Vector<CommandBuffer> _pending;
		std::atomic<u32> _spawned { 0uL };
		std::atomic<u32> _finished { 0uL };
	};
}

TEST_F(Timeline, TimelineWaitableCompletes) {
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto value = timeline.signal();

	std::atomic<u32> done { 0uL };
	const auto waitable = timeline.waitable(value);
	const auto drain = drainOnExit(timeline);
	onFiber([&] {
		waitable->wait();
		++done;
	});

	signalOnGpu(timeline, value);
	ASSERT_TRUE(eventually(done, 1uL));
	EXPECT_GE(device()->vkDevice().getSemaphoreCounterValue(timeline.semaphore()), value);
	EXPECT_TRUE(timeline.waitable(value)->isSet());
}

TEST_F(Timeline, TimelineWaitableOfReachedValueIsSetWithoutParking) {
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto value = timeline.signal();
	const auto drain = drainOnExit(timeline);

	signalOnGpu(timeline, value);
	const auto sem = timeline.semaphore();
	const auto result = device()->vkDevice().waitSemaphores(
		::vk::SemaphoreWaitInfo { {}, 1uL, reinterpret_cast<const ::vk::Semaphore*>(&sem), &value },
		5'000'000'000uLL
	);
	ASSERT_EQ(result, ::vk::Result::eSuccess);

	// Counter first: set on return, no completer round trip.
	EXPECT_TRUE(timeline.waitable(value)->isSet());
}

TEST_F(Timeline, TimelineWakesForLowerValueRegisteredLater) {
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto low = timeline.signal();
	const auto high = timeline.signal();

	// The completer blocks on `high` before `low` exists.
	const auto highWaitable = timeline.waitable(high);
	// Force the order: wait until the completer targets `high` before `low` registers.
	const auto targeted = std::chrono::steady_clock::now() + testDeadline;
	while (timeline.waitingFor() != high && std::chrono::steady_clock::now() < targeted) {
		std::this_thread::yield();
	}

	ASSERT_EQ(timeline.waitingFor(), high);
	const auto lowWaitable = timeline.waitable(low);

	std::atomic<u32> done { 0uL };
	const auto drain = drainOnExit(timeline);
	onFiber([&] {
		lowWaitable->wait();
		++done;
	});

	signalOnGpu(timeline, low);
	ASSERT_TRUE(eventually(done, 1uL));
	EXPECT_FALSE(highWaitable->isSet());

	signalOnGpu(timeline, high);
	onFiber([&] {
		highWaitable->wait();
		++done;
	});
	ASSERT_TRUE(eventually(done, 2uL));
}

TEST_F(Timeline, TimelineShutdownReleasesWaiters) {
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto never = timeline.signal();

	std::atomic<u32> done { 0uL };
	const auto waitable = timeline.waitable(never);
	const auto drain = drainOnExit(timeline);
	onFiber([&] {
		waitable->wait();
		++done;
	});

	timeline.shutdown();
	ASSERT_TRUE(eventually(done, 1uL));
	EXPECT_LT(device()->vkDevice().getSemaphoreCounterValue(timeline.semaphore()), never);
	// After shutdown every value yields a set Signal.
	EXPECT_TRUE(timeline.waitable(timeline.signal())->isSet());
}

TEST_F(Timeline, TimelineStressManyWaitersManyValues) {
	constexpr u64 values = 64uLL;
	constexpr u32 waitersPerValue = 4uL;

	// Retention covers every value, so no Signal is pruned while a fiber may still wait on it.
	driver::vk::VkTimeline timeline { device()->vkDevice(), values + 1uLL };

	std::atomic<u32> done { 0uL };
	std::atomic<u32> early { 0uL };
	const auto semaphore = timeline.semaphore();
	const auto vkDevice = device()->vkDevice();
	const auto drain = drainOnExit(timeline);

	for (u64 i = 0uLL; i < values; ++i) {
		const auto value = timeline.signal();
		for (u32 w = 0uL; w < waitersPerValue; ++w) {
			// Register from the fiber, mixing registrations before and after the GPU reached the value.
			onFiber([&, value] {
				timeline.waitable(value)->wait();
				if (vkDevice.getSemaphoreCounterValue(semaphore) < value) {
					++early;
				}

				++done;
			});
		}

		signalOnGpu(timeline, value);
	}

	ASSERT_TRUE(eventually(done, static_cast<u32>(values) * waitersPerValue));
	EXPECT_EQ(early.load(), 0uL);
}

TEST_F(Timeline, TimelinePrunesReachedOutsideRetainWindow) {
	driver::vk::VkTimeline timeline { device()->vkDevice(), 2uLL };
	const auto drain = drainOnExit(timeline);
	const auto v1 = timeline.signal();
	const auto v2 = timeline.signal();
	const auto v3 = timeline.signal();

	const auto s1 = timeline.waitable(v1);
	const auto s2 = timeline.waitable(v2);
	const auto s3 = timeline.waitable(v3);
	const auto reached = timeline.waitable(0uLL);
	ASSERT_NE(s1.get(), reached.get());

	signalOnGpu(timeline, v2);
	const auto deadline = std::chrono::steady_clock::now() + testDeadline;
	while (not s2->isSet() && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
	}

	ASSERT_TRUE(s2->isSet());

	// Inside the window (v3 - v1 < 2) nothing is pruned.
	EXPECT_EQ(timeline.waitable(v1).get(), s1.get());
	// v3 - v1 == 2 prunes v1; v2 stays, so a reference held inside the window is still the live, set Signal.
	EXPECT_EQ(timeline.waitable(v3).get(), s3.get());
	EXPECT_EQ(timeline.waitable(v1).get(), reached.get());
	EXPECT_TRUE(timeline.waitable(v1)->isSet());
	EXPECT_EQ(timeline.waitable(v2).get(), s2.get());
	EXPECT_TRUE(s2->isSet());
	EXPECT_FALSE(s3->isSet());
}

TEST_F(Timeline, TimelineMaxRetainNeverPrunes) {
	driver::vk::VkTimeline timeline { device()->vkDevice(), ~0uLL };
	const auto drain = drainOnExit(timeline);
	const auto v1 = timeline.signal();
	const auto s1 = timeline.waitable(v1);

	signalOnGpu(timeline, v1);
	const auto deadline = std::chrono::steady_clock::now() + testDeadline;
	while (not s1->isSet() && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
	}

	ASSERT_TRUE(s1->isSet());

	// `v1 + ~0` wraps below 1000; the subtraction form keeps v1.
	std::ignore = timeline.waitable(1000uLL);
	EXPECT_EQ(timeline.waitable(v1).get(), s1.get());
}

TEST_F(Timeline, TimelineWaiterOutlivesPrunedSignal) {
	driver::vk::VkTimeline timeline { device()->vkDevice(), 2uLL };
	const auto drain = drainOnExit(timeline);
	const auto v1 = timeline.signal();
	std::ignore = timeline.signal();
	const auto v3 = timeline.signal();

	// The waiter holds v1's Signal before it is pruned.
	const auto held = timeline.waitable(v1);
	signalOnGpu(timeline, v1);
	const auto deadline = std::chrono::steady_clock::now() + testDeadline;
	while (not held->isSet() && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::yield();
	}

	ASSERT_TRUE(held->isSet());

	// v3 - v1 >= retain prunes v1 from the map; a pruned reached value maps to the shared reached Signal, not `held`.
	// (No use_count check: the completer may still hold a transient share.)
	std::ignore = timeline.waitable(v3);
	EXPECT_NE(timeline.waitable(v1).get(), held.get());

	std::atomic<u32> done { 0uL };
	onFiber([&] {
		held->wait();
		++done;
	});
	ASSERT_TRUE(eventually(done, 1uL));
}
