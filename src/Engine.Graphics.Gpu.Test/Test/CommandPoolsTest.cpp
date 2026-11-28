#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Accel.Command;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::render::graph;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	inline constexpr static auto testDeadline = std::chrono::seconds { 5 };
	inline constexpr static u32 wordCount = 16uL;
	inline constexpr static u32 fillValue = 0xC0FFEEuL;
	constexpr TargetExtent target { math::uivec3 { 256, 256, 1 } };

	/**
	 * @details Fiber runtime on the headless engine; the timeline wait parks a fiber (or blocks a thread), waits in tests are bounded.
	 */
	class CommandPoolsGpu :
		public GpuTest {
	protected:
		engine::core::Modules _modules;
		uptr<engine::Scheduler> _scheduler;
		std::atomic<u32> _spawned { 0uL };
		std::atomic<u32> _finished { 0uL };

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
	};

	class FillBody final :
		public PassBody {
	public:
		explicit FillBody(const vk::Buffer buffer_) :
			_buffer(buffer_) {}

		vk::Buffer _buffer;

		void record(ref<PassContext> context_) override {
			context_.commands().lambda(
				[buffer = _buffer](ref<engine::accel::AccelCommandBuffer> cmd_) {
					cmd_.vkCommandBuffer().fillBuffer(buffer, 0uLL, VK_WHOLE_SIZE, fillValue);
				}
			);
		}
	};
}

TEST_F(CommandPoolsGpu, PoolResetWaitsForTimeline) {
	CommandPools pools { device() };
	driver::vk::VkTimeline timeline { device()->vkDevice() };
	const auto value = timeline.signal();
	std::atomic<u32> done { 0uL };

	// One pool per slot, each with a buffer, so reset has something to filter.
	auto cmd0 = pools.acquire(0uL).make();
	auto cmd = pools.acquire(1uL).make();
	cmd0.begin();
	cmd0.end();

	// Slot 0 has nothing in flight: resets at once.
	onFiber(
		[&] {
			pools.reset(0uL, timeline, 0uLL);
			++done;
		}
	);
	ASSERT_TRUE(eventually(done, 1uL));
	EXPECT_EQ(pools.resets(), 1uLL);

	onFiber(
		[&] {
			pools.reset(1uL, timeline, value);
			++done;
		}
	);
	// Only gives a premature reset the chance to show; the positive direction is awaited below.
	std::this_thread::sleep_for(std::chrono::milliseconds { 50 });
	EXPECT_EQ(pools.resets(), 1uLL);
	EXPECT_EQ(done.load(), 1uL);

	const auto queue = device()->graphicsQueue();
	cmd.begin();
	cmd.end();
	const auto infos = std::array { vk::CommandBufferSubmitInfo { cmd.vkCommandBuffer() } };
	const auto signals = std::array {
		vk::SemaphoreSubmitInfo { timeline.semaphore(), value, vk::PipelineStageFlagBits2::eAllCommands }
	};
	driver::vk::submit2(queue->vkQueue(), infos, {}, signals);

	const bool finished = eventually(done, 2uL);
	timeline.shutdown();
	EXPECT_TRUE(eventually(_finished, _spawned.load()));
	queue->vkQueue().waitIdle();

	ASSERT_TRUE(finished);
	EXPECT_EQ(pools.resets(), 2uLL);

	// The slot-1 buffer is recordable again after its pool reset.
	cmd.begin();
	cmd.end();
	const auto again = std::array { vk::CommandBufferSubmitInfo { cmd.vkCommandBuffer() } };
	driver::vk::submit2(queue->vkQueue(), again, {}, {});
	queue->vkQueue().waitIdle();
	cmd.release();
	cmd0.release();
}

TEST_F(CommandPoolsGpu, PassBodyRecordsThroughTranslatorOverload) {
	const auto bytes = static_cast<u64>(wordCount) * sizeof(u32);
	HostBuffer storage { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
	std::ranges::fill(storage.words(), 0uL);

	Declaration decl {};
	ExpandedGraph graph {};
	graph.declaration = decl;
	auto spans = lifetimes(order(graph), graph);
	auto compiled = Arci<CompiledGraph>::create(
		GraphKey {}, std::move(graph), Vector<PassHandle> {}, std::move(spans), FrameBarriers {}, Vector<SwitchRange> {}, Vector<engine::accel::FixedState> {}
	);
	DeviceBlockSource source { device() };
	ResourcePool resources { source };
	FrameState state { device(), resources, compiled, [](StringView) { return 0uLL; }, target };

	engine::render::cmd::RenderCommandBuffer commands {};
	const engine::accel::FixedState fixed {};
	PassContext context { state, commands, nullptr, fixed, 0uL, 0uLL };
	FillBody body { storage.buffer.buffer };
	commands.begin();
	body.record(context);
	commands.end();

	CommandPools pools { device() };
	auto& pool = pools.acquire(0uL);
	engine::accel::AccelCommandBuffer cmd { pool.make() };
	// The recorded Begin/End commands open and close the buffer; it must not be begun beforehand.
	auto translator = make_uptr<driver::vk::VkRCmdTranslator>();
	struct NoResolver final :
		driver::vk::VkGraphResolver {
		VkImage image(const engine::render::graph::ResourceHandle) const override { throw std::runtime_error("unused"); }

		VkImageView view(ref<const engine::render::graph::ResourceView>) const override { throw std::runtime_error("unused"); }

		VkBuffer buffer(const engine::render::graph::ResourceHandle) const override { throw std::runtime_error("unused"); }
	};
	const auto resolver = NoResolver {};
	auto descriptors = driver::vk::VkDescriptorArena { device()->vkDevice() };
	auto uploads = driver::vk::VkUploadArena { device()->vkPhysicalDevice(), device()->vkDevice() };
	auto target = driver::vk::VkTarget { cmd, resolver, descriptors, uploads, *device() };
	translator->record(&commands, target);

	const auto queue = device()->graphicsQueue();
	const auto infos = std::array { vk::CommandBufferSubmitInfo { cmd.vkCommandBuffer() } };
	driver::vk::submit2(queue->vkQueue(), infos, {}, {});
	queue->vkQueue().waitIdle();
	cmd.release();

	EXPECT_TRUE(std::ranges::all_of(storage.words(), [](const u32 word_) { return word_ == fillValue; }));
}
