#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "GpuTest.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Async;
import Engine.Core;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;
#endif

namespace hg::test::gpu {
	namespace rg = hg::engine::render::graph;

	inline constexpr static auto testDeadline = std::chrono::seconds { 5 };
	inline constexpr static auto workerCount = 2uL;

	struct NoBody {};

	class LambdaBody final :
		public rg::PassBody {
	public:
		explicit LambdaBody(std::function<void(ref<rg::PassContext>)> fn_) :
			_fn(std::move(fn_)) {}

	private:
		std::function<void(ref<rg::PassContext>)> _fn;

	public:
		void record(ref<rg::PassContext> context_) override {
			_fn(context_);
		}
	};

	[[nodiscard]] inline Arci<rg::CompiledGraph> compile(rg::Declaration decl_, const bool switches_ = false) {
		rg::ExpandedGraph graph {};
		graph.declaration = std::move(decl_);
		graph.live.assign(graph.declaration.passes.size(), true);
		auto ordered = rg::order(graph);
		auto barriers = rg::deriveBarriers(ordered, graph);
		auto spans = rg::lifetimes(ordered, graph);
		auto states = rg::derivePassStates(ordered, graph);
		assert(states.has_value());
		auto ranges = switches_ ? rg::buildSwitchRanges(ordered, graph) : Vector<rg::SwitchRange> {};
		return Arci<rg::CompiledGraph>::create(
			rg::GraphKey {}, std::move(graph), std::move(ordered), std::move(spans), std::move(barriers), std::move(ranges), std::move(*states)
		);
	}

	/**
	 * A binary semaphore that signals only once `release()` ran, to hold a frame back on the GPU.
	 * shortcut: FrameSync is binary-only, so the host-signalled timeline behind it is an unresolved dependency of a binary signal;
	 * VUID-vkQueueSubmit2-semaphore-03873 is tolerated for that, a host-set VkEvent gate is invalid too (VUID-vkSetEvent-event-09543).
	 * Only tests need this gate, so FrameSync stays binary for it; once FrameSync takes timeline waits for a production reason
	 * (cross-queue lanes), gate the frame on the host timeline directly and drop the tolerated VUID.
	 */
	class HostGate {
	public:
		explicit HostGate(ref<const sptr<engine::graphics::Device>> device_, ref<ValidationCapture> validation_) :
			_device(device_),
			_expected(validation_.expect("VUID-vkQueueSubmit2-semaphore-03873")) {
			const auto vkDevice = _device->vkDevice();
			const auto typeInfo = vk::SemaphoreTypeCreateInfo { vk::SemaphoreType::eTimeline, 0uLL };
			_host = vkDevice.createSemaphore(vk::SemaphoreCreateInfo { {}, &typeInfo });
			_relay = vkDevice.createSemaphore(vk::SemaphoreCreateInfo { {}, &typeInfo });
			semaphore = vkDevice.createSemaphore({});

			const auto relayWait = vk::SemaphoreSubmitInfo { _host, 1uLL, vk::PipelineStageFlagBits2::eAllCommands };
			const auto relaySignal = vk::SemaphoreSubmitInfo { _relay, 1uLL, vk::PipelineStageFlagBits2::eAllCommands };
			withLock(
				_device->transferQueue()->submitMutex(),
				[&] {
					_device->transferQueue()->vkQueue().submit2(vk::SubmitInfo2 { {}, 1uL, &relayWait, 0uL, nullptr, 1uL, &relaySignal });
				}
			);

			const auto wait = vk::SemaphoreSubmitInfo { _relay, 1uLL, vk::PipelineStageFlagBits2::eAllCommands };
			const auto signal = vk::SemaphoreSubmitInfo { semaphore, 0uLL, vk::PipelineStageFlagBits2::eAllCommands };
			withLock(
				_device->graphicsQueue()->submitMutex(),
				[&] {
					_device->graphicsQueue()->vkQueue().submit2(vk::SubmitInfo2 { {}, 1uL, &wait, 0uL, nullptr, 1uL, &signal });
				}
			);
		}

		HostGate(ref<const HostGate>) = delete;

		~HostGate() {
			release();
			_device->graphicsQueue()->vkQueue().waitIdle();
			_device->transferQueue()->vkQueue().waitIdle();
			_device->vkDevice().destroySemaphore(semaphore);
			_device->vkDevice().destroySemaphore(_relay);
			_device->vkDevice().destroySemaphore(_host);
		}

	public:
		vk::Semaphore semaphore;

	private:
		sptr<engine::graphics::Device> _device;
		ValidationCapture::ExpectedValidation _expected;
		vk::Semaphore _host;
		vk::Semaphore _relay;
		mutable bool _released = false;

	public:
		/** Lets the held work run; `semaphore` signals once it did. */
		void release() const {
			if (std::exchange(_released, true)) {
				return;
			}

			_device->vkDevice().signalSemaphore(vk::SemaphoreSignalInfo { _host, 1uLL });
		}
	};

	class ExecutorGpu :
		public GpuTest {
	public:
		/** Runs one frame on a fiber; false in `finished` on a hang, `threw` when `execute` threw. */
		struct Outcome {
			bool finished;
			bool threw;
		};

	protected:
		/** The render target a test draws into; fresh per test, like the fixture. */
		const engine::render::RenderTargetKey targetKey = engine::render::generate_render_target_key();

		engine::core::Modules _modules;
		uptr<engine::Scheduler> _scheduler;
		std::atomic<u32> _spawned { 0uL };
		std::atomic<u32> _finished { 0uL };

		void SetUp() override {
			GpuTest::SetUp();
			_scheduler = make_uptr<engine::CompScheduler>();
			_modules.addRootModule(*_scheduler);
			_scheduler->setup(workerCount, engine::Scheduler::default_worker_reserve, {});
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

		/** Runs `fn_` on a fiber and blocks the test thread on a latch; a throw is rethrown here. Test thread only: blocks the caller. */
		void awaitOnFiber(mref<std::function<void()>> fn_) {
			std::latch done { 1 };
			std::exception_ptr error {};
			onFiber(
				[&, fn = std::move(fn_)]() mutable {
					try {
						fn();
					} catch (...) {
						error = std::current_exception();
					}
					// Captures must die before the test thread resumes.
					fn = nullptr;
					done.count_down();
				}
			);
			done.wait();
			if (error) {
				std::rethrow_exception(error);
			}
		}

		[[nodiscard]] Outcome runFrame(
			ref<rg::Executor> executor_,
			ref<const rg::CompiledGraph> compiled_,
			ref<rg::FrameState> state_,
			ref<driver::vk::VkTimeline> timeline_,
			const std::span<const u32> selection_,
			const std::span<const ptr<rg::PassBody>> bodies_,
			const std::span<const ptr<const rg::PersistentResource>> written_ = {},
			const std::span<const nmpt<const engine::accel::AccelerationPipeline>> pipelines_ = {}
		) {
			std::atomic<u32> done { 0uL };
			std::atomic<bool> threw { false };
			onFiber(
				[&] {
					try {
						const auto value = executor_.execute(compiled_, state_, 0uL, selection_, bodies_, timeline_, 0uLL, written_, {}, {}, {}, pipelines_);
						timeline_.waitable(value)->wait();
					} catch (const std::exception&) {
						threw = true;
					}

					++done;
				}
			);
			const bool finished = eventually(done, 1uL);
			return Outcome { finished, threw.load() };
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
}
