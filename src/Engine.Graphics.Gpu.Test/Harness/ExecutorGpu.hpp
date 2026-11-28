#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "GpuTest.hpp"

import Engine.Accel.Pipeline;
import Engine.Core;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;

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

	class ExecutorGpu :
		public GpuTest {
	public:
		/** Runs one frame on a fiber; false in `finished` on a hang, `threw` when `execute` threw. */
		struct Outcome {
			bool finished;
			bool threw;
		};

	protected:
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
