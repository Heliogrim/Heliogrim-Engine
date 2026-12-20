#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine::render::graph;
namespace ir = hg::engine::accel::lang::ir;

namespace hg::test::gpu {
	namespace {
		/** Holds `SceneBlock::declare` on a scheduler worker, so a compile stays in flight on demand. */
		std::atomic<bool> holdCompile { false };

		/** The size of the device-scoped `lut` buffer a compile declares; 0 declares none. */
		std::atomic<u64> lutBytes { 0uLL };
		std::atomic<u32> declared { 0uL };

		/** The blocks here declare no effects, so the source is never asked. */
		class NoInterfaces final :
			public InterfaceSource {
		public:
			Result<Vector<ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef, ref<const Specialisation>) override {
				return Expected<Vector<ir::InterfaceDesc>> { Vector<ir::InterfaceDesc> {} };
			}

			Vector<String> materialBindingIds(EffectRef) override {
				return {};
			}
		};

		/** Leaks every task unrun and reports no workers, like `CompScheduler::destroy` leaves its queue. */
		class DroppingScheduler final :
			public engine::Scheduler {
		public:
			void setup(u32, u32, ref<const engine::scheduler::LanePolicyConfig>) override {}

			void finalize() override {}

			void destroy() override {}

			void delay(mref<task_handle_type>, const u32) override {}

			void exec(mref<task_handle_type>) override {}

			void execResolved(mref<task_handle_type>) override {}

			void execBoostable(mref<task_handle_type>, ptr<engine::scheduler::BoostCell>) override {}

			[[nodiscard]] const non_owning_rptr<engine::scheduler::CompositePipeline> getCompositePipeline() const noexcept override {
				return nullptr;
			}

			bool execOnStage(mref<task_handle_type>, const non_owning_rptr<const engine::scheduler::Stage>) override {
				return false;
			}

			bool execOnStages(
				mref<task_handle_type>,
				const non_owning_rptr<const engine::scheduler::Stage>,
				const non_owning_rptr<const engine::scheduler::Stage>
			) override {
				return false;
			}

			[[nodiscard]] size_t getWorkerCount() const override {
				return 0uz;
			}

			[[nodiscard]] bool isStopping() const noexcept override {
				return true;
			}

			[[nodiscard]] u64 queued(const engine::scheduler::Lane) const override {
				return 0uLL;
			}

			void wait() const override {}
		};

		std::atomic<u32> bodyRuns { 0uL };

		class CountBody final :
			public PassBody {
		public:
			void record(ref<PassContext>) override {
				++bodyRuns;
			}
		};

				class SceneBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				const auto deadline = std::chrono::steady_clock::now() + testDeadline;
				while (holdCompile.load() && std::chrono::steady_clock::now() < deadline) {
					std::this_thread::yield();
				}

				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource(
					"sceneColor",
					ImageDesc {
						.format = vk::Format::eR16G16B16A16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 1,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::ePersistent,
					Unwritten::eClear,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				builder_.pass<CountBody>("shade").writes(color, Access::eColorWrite);
				if (const auto bytes = lutBytes.load(); bytes != 0uLL) {
					const auto lut = builder_.resource(
						"lut",
						BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = bytes } },
						Lifetime::ePersistent,
						Unwritten::eClear,
						RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
					);
					builder_.pass<NoBody>("fillLut").kind(PassKind::eTransfer).writes(lut, Access::eTransferDst);
				}

				builder_.slot(slot("lighting")).contributes(color);
				++declared;
			}
		};

		/** Declares one pass that uses an effect, so the renderer has a pipeline to wait for. */
		class EffectBlock2 final :
			public EffectBlock {
		public:
			EffectRef effect = makeEffect();

			/** One authored vertex stage: its module is set, its `interface` stays empty as before any lowering. */
			static EffectRef makeEffect() {
				auto parsed = ir::parseModule(
					"fx.vs", "fn main() { position = f32vec4(0.0, 0.0, 0.0, 1.0); }", ir::EntryKind::eVertex,
					ir::ModuleResolver { [](StringView) -> Opt<String> { return None; } }
				);
				EXPECT_TRUE(parsed.has_value());
				auto intermediate = make_smr<engine::accel::lang::Intermediate>();
				intermediate->ir = make_smr<const ir::Module>(new ir::Module { std::move(parsed).value() });
				auto stage = make_smr<engine::accel::Stage>(engine::accel::StageFlagBits::eVertex);
				stage->setIntermediate(std::move(intermediate));
				return make_smr<const engine::accel::AccelerationEffect>(
					new engine::accel::AccelerationEffect { Guid {}, String { "fx" }, Vector<smr<engine::accel::Stage>> { std::move(stage) } }
				);
			}

			[[nodiscard]] StringView name() const noexcept override {
				return "fx";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				const auto deadline = std::chrono::steady_clock::now() + testDeadline;
				while (holdCompile.load() && std::chrono::steady_clock::now() < deadline) {
					std::this_thread::yield();
				}

				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource(
					"fxColor",
					ImageDesc {
						.format = vk::Format::eR16G16B16A16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 1,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::ePersistent,
					Unwritten::eClear,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				builder_.pass<CountBody>("shade").effect(effect).writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		/** A pipeline object without a compiled pipeline; only its presence is observed. */
		class StubPipeline final :
			public engine::accel::AccelerationPipeline {
		public:
			StubPipeline() :
				AccelerationPipeline(
					make_smr<const engine::accel::AccelerationEffect>(
						new engine::accel::AccelerationEffect { Guid {}, String { "stub" }, Vector<smr<engine::accel::Stage>> {} }
					)
				) {}
		};

		/** A list-backed source with no pipeline cache behind it; handles index the requests, and nothing resolves. */
		class ListSource :
			public InterfaceSource,
			public PipelineGate,
			public PipelineSource {
		private:
			struct Entry {
				ptr<const engine::accel::AccelerationEffect> effect = nullptr;
				FeatureSet features {};
				engine::accel::FixedState state {};
			};

		private:
			mutable std::mutex _lock {};
			std::vector<Entry> _entries {};

		public:
			[[nodiscard]] Result<Vector<engine::accel::lang::ir::InterfaceDesc>, engine::diag::Diagnostic> interfacesOf(EffectRef effect_, ref<const Specialisation>) override {
				auto interfaces = engine::accel::describeInterfaces(*effect_);
				const auto& stages = effect_->getStages();
				for (auto index = 0uz; index < stages.size() && index < interfaces.size(); ++index) {
					const auto intermediate = stages[index]->getIntermediate();
					if (intermediate != nullptr && intermediate->ir != nullptr && intermediate->interface.entries.empty()) {
						interfaces[index] = engine::accel::lang::ir::describeInterface(*intermediate->ir);
					}
				}

				return Expected<Vector<engine::accel::lang::ir::InterfaceDesc>> { std::move(interfaces) };
			}

			[[nodiscard]] Vector<String> materialBindingIds(EffectRef) override {
				return {};
			}

			[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, Urgency) override {
				std::lock_guard guard { _lock };
				const auto found = std::ranges::find_if(
					_entries,
					[&](const Entry& entry_) {
						return entry_.effect == desc_.effect.get() && entry_.features == desc_.specialisation.features && entry_.state == desc_.state;
					}
				);
				if (found != _entries.end()) {
					return PipelineHandle { static_cast<u32>(found - _entries.begin()) };
				}

				_entries.push_back(Entry { desc_.effect.get(), desc_.specialisation.features, desc_.state });
				return PipelineHandle { static_cast<u32>(_entries.size() - 1uz) };
			}

			[[nodiscard]] u64 driverCreates() const noexcept override {
				return 0uLL;
			}

			[[nodiscard]] u32 inflight() const noexcept override {
				return 0uL;
			}

			[[nodiscard]] nmpt<const engine::accel::AccelerationPipeline> resolve(PipelineHandle) const noexcept override {
				return nullptr;
			}
		};

		/** Keeps the pipelines unresolved while `held` is set, as a slow background step would. */
		class HeldPipelines final :
			public ListSource {
		public:
			std::atomic<bool> held { true };
			/* only compiles call `prepare`; a frame that did would be compiling on the render tick */
			std::atomic<u32> prepares { 0uL };
			Specialisation last {};
			StubPipeline stub {};

			[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, Urgency urgency_) override {
				++prepares;
				last = desc_.specialisation;
				return ListSource::prepare(desc_, urgency_);
			}

			[[nodiscard]] u64 driverCreates() const noexcept override {
				return prepares.load();
			}

			[[nodiscard]] nmpt<const engine::accel::AccelerationPipeline> resolve(PipelineHandle handle_) const noexcept override {
				return held.load() || handle_ == PipelineHandle {} ? nullptr : &stub;
			}
		};

		/** Captures every description a compile hands to the gate. */
		class DescSource final :
			public ListSource {
		public:
			std::mutex lock {};
			std::vector<PassPipelineDesc> descs {};

		public:
			[[nodiscard]] PipelineHandle prepare(ref<const PassPipelineDesc> desc_, Urgency urgency_) override {
				{
					std::lock_guard guard { lock };
					descs.push_back(desc_);
				}

				return ListSource::prepare(desc_, urgency_);
			}
		};

		/** A history resource (read of the previous frame) and a keep-last persistent, both written per frame; records what `valid` says. */
		constexpr u32 historyIndex = 0uL;
		constexpr u32 keepIndex = 1uL;
		std::mutex validLock {};
		std::vector<std::pair<bool, bool>> validSeen {};

		class ValidBody final :
			public PassBody {
		public:
			void record(ref<PassContext> context_) override {
				std::lock_guard guard { validLock };
				++bodyRuns;
				validSeen.emplace_back(context_.valid(ResourceHandle { historyIndex }), context_.valid(ResourceHandle { keepIndex }));
			}
		};

		std::atomic<u32> leftRuns { 0uL };
		std::atomic<u32> rightRuns { 0uL };

		class LeftBody final :
			public PassBody {
		public:
			void record(ref<PassContext>) override {
				++leftRuns;
			}
		};

		class RightBody final :
			public PassBody {
		public:
			void record(ref<PassContext>) override {
				++rightRuns;
			}
		};

		/** One effect pass writing a 6-layer cube through a fixed view mask. */
		class CubeBlock final :
			public EffectBlock {
		public:
			EffectRef effect = EffectBlock2::makeEffect();

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "cube";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource(
					"cubeColor",
					ImageDesc {
						.format = vk::Format::eR16G16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 6,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = true
					},
					Lifetime::ePersistent,
					Unwritten::eClear,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				builder_.pass<LeftBody>("cube").effect(effect).views(0x3FuL).writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		/** A two-branch switch `fog`, one pass with an effect per branch, so compiles request pipelines. */
		class FogBlock final :
			public EffectBlock {
		public:
			EffectRef effect = EffectBlock2::makeEffect();

			[[nodiscard]] StringView name() const noexcept override {
				return "fog";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource(
					"fogColor",
					ImageDesc {
						.format = vk::Format::eR16G16B16A16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 1,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::ePersistent,
					Unwritten::eClear,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				builder_.switch_("fog", 2u)
				        .branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<LeftBody>("off").effect(effect).writes(color, Access::eColorWrite); })
				        .branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<RightBody>("on").effect(effect).writes(color, Access::eColorWrite); });
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		class HistoryBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "history";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto hist = builder_.resource(
					"hist",
					ImageDesc {
						.format = vk::Format::eR16G16B16A16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 1,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::eHistory,
					Unwritten::eKeepLast,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				// the read of last frame's version is ordered before this frame's write
				const auto keep = builder_.resource(
					"keep",
					ImageDesc {
						.format = vk::Format::eR16G16B16A16Sfloat,
						.extent = ExtentRule {
							.mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F
						},
						.layers = 1,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::ePersistent,
					Unwritten::eKeepLast,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				auto pass = builder_.pass<ValidBody>("readPrevious");
				pass.reads(builder_.previous(hist), Access::eSampled);
				pass.writes(hist, Access::eColorWrite);
				pass.writes(keep, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(hist);
			}
		};

		TargetExtent extentOf(const u32 size_) {
			return TargetExtent { .extent = math::uivec3 { size_, size_, 1 } };
		}
	}

	class GraphRendererGpu :
		public ExecutorGpu {
	protected:
		BlockRegistry registry {};
		NoInterfaces source {};
		const FeatureSet features { feature("sceneView") };

		void TearDown() override {
			holdCompile = false;
			lutBytes = 0uLL;
			ExecutorGpu::TearDown();
		}

		void SetUp() override {
			ExecutorGpu::SetUp();
			ASSERT_TRUE(registry.add(make_uptr<SceneBlock>()).has_value());
		}

		/** Runs frames on a fiber until `until_` holds or the shared deadline passes. */
		template <typename Fn_>
		bool pump(
			ref<GraphRenderer> renderer_,
			const u32 size_,
			const Settings settings_,
			ref<std::vector<FrameResult>> out_,
			Fn_&& until_,
			const ptr<const FeatureSet> features_ = nullptr
		) {
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			while (std::chrono::steady_clock::now() < deadline) {
				std::atomic<u32> done { 0uL };
				FrameResult result {};
				device()->graphicsQueue()->extract();
				onFiber(
					[&] {
						result = renderer_.frame(
							FrameTarget { .key = targetKey, .extent = extentOf(size_), .slot = 0uL },
							features_ != nullptr ? *features_ : features,
							settings_,
							out_.size(),
							SwitchState {},
							ImportMap {}
						);
						++done;
					}
				);
				if (not eventually(done, 1uL)) {
					return false;
				}

				out_.push_back(result);
				if (until_(result)) {
					return true;
				}

				std::this_thread::yield();
			}

			return false;
		}

		/** One frame of target 1 at 64 carrying `sync_`. */
		FrameResult once(ref<GraphRenderer> renderer_, ref<const FrameSync> sync_, const u64 frame_, const u32 slot_ = 0uL) {
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			onFiber(
				[&] {
					result = renderer_.frame(
						FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = slot_ },
						features,
						Settings {},
						frame_,
						SwitchState {},
						ImportMap {},
						sync_
					);
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		}

		/** An empty submit that waits `wait_` and signals `signal_` (either may be null). */
		void submitEmpty(const vk::Semaphore wait_, const vk::Semaphore signal_) {
			FrameSync sync {};
			if (wait_) { sync.waits.push_back(wait_); }

			if (signal_) { sync.signals.push_back(signal_); }

			concurrent::SpinLock submit { device()->graphicsQueue()->submitMutex() };
			sync.submit(device()->graphicsQueue()->vkQueue());
		}
	};

	/* binary semaphore misuse (double signal, wait without a pending signal) is what the validation layer reports */
	TEST_F(GraphRendererGpu, FrameSignalsBinarySemaphore) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		const auto semaphore = device()->vkDevice().createSemaphore({});
		const FrameSync sync { .waits = {}, .waitStages = {}, .signals = { semaphore } };
		EXPECT_TRUE(once(renderer, sync, frames.size()).rendered);

		// a missing signal must fail on the fence, not hang
		const auto fence = device()->vkDevice().createFence({});
		const auto wait = vk::SemaphoreSubmitInfo { semaphore, 0uLL, vk::PipelineStageFlagBits2::eAllCommands };
		{
			concurrent::SpinLock submit { device()->graphicsQueue()->submitMutex() };
			(void)device()->graphicsQueue()->vkQueue().submit2(vk::SubmitInfo2 { {}, 1uL, &wait, 0uL, nullptr, 0uL, nullptr }, fence);
		}

		// ASSERT: a missing signal leaves the queue blocked, so waitIdle below would hang.
		ASSERT_EQ(device()->vkDevice().waitForFences(fence, true, 1'000'000'000uLL), vk::Result::eSuccess);
		device()->graphicsQueue()->vkQueue().waitIdle();
		device()->vkDevice().destroyFence(fence);
		device()->vkDevice().destroySemaphore(semaphore);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, FrameWaitsBinarySemaphore) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		const auto semaphore = device()->vkDevice().createSemaphore({});
		submitEmpty(nullptr, semaphore);
		const FrameSync sync { .waits = { semaphore }, .waitStages = {}, .signals = {} };
		const auto result = once(renderer, sync, frames.size());
		ASSERT_TRUE(result.rendered);
		const auto timeline = renderer.timeline();
		EXPECT_EQ(device()->vkDevice().waitSemaphores(vk::SemaphoreWaitInfo { {}, 1uL, &timeline, &result.value }, 1'000'000'000uLL), vk::Result::eSuccess);
		// signalling again is valid only when the frame consumed the first signal
		submitEmpty(nullptr, semaphore);
		submitEmpty(semaphore, nullptr);
		device()->graphicsQueue()->vkQueue().waitIdle();
		device()->vkDevice().destroySemaphore(semaphore);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, ThirdFrameWaitsForSlotOfFirst) {
		auto renderer = GraphRenderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		auto frames = std::vector<FrameResult> {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		const auto base = frames.size();

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		const auto first = once(renderer, gated, base, 0uL);
		ASSERT_TRUE(first.rendered);
		ASSERT_TRUE(once(renderer, FrameSync {}, base + 1uz, 1uL).rendered);

		// the third frame reuses slot 0: it has to retire the first, which the host holds back
		auto started = std::atomic<u32> { 0uL };
		auto done = std::atomic<u32> { 0uL };
		auto completedAtReturn = std::atomic<u64> { 0uLL };
		auto third = FrameResult {};
		onFiber(
			[&] {
				++started;
				third = renderer.frame(
					FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL },
					features,
					Settings {},
					base + 2uz,
					SwitchState {},
					ImportMap {},
					FrameSync {}
				);
				completedAtReturn = device()->vkDevice().getSemaphoreCounterValue(renderer.timeline());
				++done;
			}
		);
		ASSERT_TRUE(eventually(started, 1uL));
		// shortcut: a frame parked in the retire wait is not observable without new production API; a skipped wait shows only as a return
		// before the release or ahead of the first frame, upgrade when the executor exposes a retire-wait hook or counter
		EXPECT_EQ(done.load(), 0uL);

		hold.release();
		ASSERT_TRUE(eventually(done, 1uL));
		// the frame came back only after the first one completed
		EXPECT_GE(completedAtReturn.load(), first.value);
		EXPECT_TRUE(third.rendered);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, FirstFrameOfSlotDoesNotWaitForOtherSlots) {
		auto renderer = GraphRenderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		auto frames = std::vector<FrameResult> {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(once(renderer, gated, frames.size(), 0uL).rendered);

		// slot 1 builds its frame state while slot 0's frame is held; the store entries it acquires already exist, so nothing ties it to that frame
		auto done = std::atomic<u32> { 0uL };
		auto second = FrameResult {};
		onFiber(
			[&] {
				second = renderer.frame(
					FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 1uL },
					features,
					Settings {},
					frames.size() + 1uz,
					SwitchState {},
					ImportMap {},
					FrameSync {}
				);
				++done;
			}
		);
		const auto returned = eventually(done, 1uL);
		// released before asserting, so a frame parked on the held one finishes inside the test
		hold.release();
		ASSERT_TRUE(eventually(done, 1uL));

		EXPECT_TRUE(returned) << "slot 1's first frame waited for slot 0's held frame";
		EXPECT_TRUE(second.rendered);
		device()->graphicsQueue()->vkQueue().waitIdle();
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, ResizeOnOtherSlotKeepsPersistentsOfHeldFrame) {
		auto renderer = GraphRenderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		auto frames = std::vector<FrameResult> {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(once(renderer, gated, frames.size(), 0uL).rendered);

		// slot 1 renders at another extent: it replaces the target-relative persistents that the held frame on slot 0 reads
		auto done = std::atomic<u32> { 0uL };
		auto resized = FrameResult {};
		onFiber(
			[&] {
				resized = renderer.frame(
					FrameTarget { .key = targetKey, .extent = extentOf(128uL), .slot = 1uL },
					features,
					Settings {},
					frames.size() + 1uz,
					SwitchState {},
					ImportMap {},
					FrameSync {}
				);
				++done;
			}
		);
		const auto returned = eventually(done, 1uL);
		hold.release();
		ASSERT_TRUE(eventually(done, 1uL));

		EXPECT_TRUE(returned) << "the resize on slot 1 waited for slot 0's held frame";
		EXPECT_TRUE(resized.rendered);
		device()->graphicsQueue()->vkQueue().waitIdle();
		device()->graphicsQueue()->extract();
		// a replaced persistent freed while the held frame still read it shows as a destroy-in-use error
		const auto& messages = validation().messages();
		EXPECT_TRUE(messages.empty()) << (messages.empty() ? String {} : messages.front());
	}

	TEST_F(GraphRendererGpu, UnrenderedFrameStillConsumesSync) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		holdCompile = true;

		const auto acquired = device()->vkDevice().createSemaphore({});
		const auto presentable = device()->vkDevice().createSemaphore({});
		submitEmpty(nullptr, acquired);
		const FrameSync sync { .waits = { acquired }, .waitStages = {}, .signals = { presentable } };
		EXPECT_FALSE(once(renderer, sync, 0uLL).rendered);
		submitEmpty(presentable, nullptr);
		submitEmpty(nullptr, acquired);
		submitEmpty(acquired, nullptr);
		holdCompile = false;
		device()->graphicsQueue()->vkQueue().waitIdle();
		device()->vkDevice().destroySemaphore(presentable);
		device()->vkDevice().destroySemaphore(acquired);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, DroppedCompileTaskPanicsInsteadOfHanging) {
		// the lambda keeps the commas of the constructor call out of the macro arguments
		const auto dropAndDestroy = [&] {
			DroppingScheduler dropping {};
			GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), dropping, source };
			(void)once(renderer, FrameSync {}, 0uLL);
		};
		EXPECT_DEATH(dropAndDestroy(), "scheduler stopped");
	}

	TEST_F(GraphRendererGpu, SettingChangeSwapsAtFrameBoundary) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		const auto a = keyOf(Shape { "forward", { slot("lighting") } }, features, Settings { .hash = 1uLL });
		const auto b = keyOf(Shape { "forward", { slot("lighting") } }, features, Settings { .hash = 2uLL });

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings { .hash = 1uLL }, frames, [](const auto& r_) { return r_.rendered; }));
		EXPECT_EQ(frames.back().key, a);

		// B's compile is held on a worker: the old graph keeps rendering, no frame renders nothing
		holdCompile = true;
		const auto before = frames.size();
		ASSERT_TRUE(pump(renderer, 64uL, Settings { .hash = 2uLL }, frames, [&](const auto&) { return frames.size() >= before + 5uz; }));
		for (auto i = before; i < frames.size(); ++i) {
			EXPECT_TRUE(frames[i].rendered);
			EXPECT_EQ(frames[i].key, a);
		}

		holdCompile = false;
		ASSERT_TRUE(pump(renderer, 64uL, Settings { .hash = 2uLL }, frames, [&](const auto& r_) { return r_.rendered && r_.key == b; }));
		const auto atB = frames.size();
		ASSERT_TRUE(pump(renderer, 64uL, Settings { .hash = 2uLL }, frames, [&](const auto&) { return frames.size() >= atB + 3uz; }));

		// once B rendered, A never renders again
		bool seenB = false;
		for (auto i = before; i < frames.size(); ++i) {
			EXPECT_TRUE(frames[i].rendered);
			EXPECT_TRUE(frames[i].key == a || frames[i].key == b);
			seenB = seenB || frames[i].key == b;
			EXPECT_FALSE(seenB && frames[i].key == a);
		}

		EXPECT_TRUE(seenB);
		EXPECT_EQ(renderer.compiles(), 2uLL);
	}

	TEST_F(GraphRendererGpu, ResizeRemapsWithoutRecompile) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		const auto key = frames.back().key;
		const auto compiles = renderer.compiles();

		ASSERT_TRUE(pump(renderer, 128uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		EXPECT_EQ(frames.back().key, key);
		EXPECT_EQ(frames.back().extent.extent, extentOf(128uL).extent);
		EXPECT_EQ(renderer.compiles(), compiles);
	}

	TEST_F(GraphRendererGpu, TwoTargetsAtDifferentExtentsKeepTheirPersistents) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		const auto otherKey = engine::render::generate_render_target_key();

		const auto render = [&](const engine::render::RenderTargetKey key_, const u32 size_, const u64 frame_) {
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			device()->graphicsQueue()->extract();
			onFiber(
				[&] {
					result = renderer.frame(FrameTarget { .key = key_, .extent = extentOf(size_), .slot = 0uL }, features, Settings {}, frame_, SwitchState {}, ImportMap {});
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		// the first frames wait for the compile
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		u64 frame = 0uLL;
		while (not render(targetKey, 64uL, frame++).rendered && std::chrono::steady_clock::now() < deadline) {}

		ASSERT_TRUE(render(otherKey, 128uL, frame++).rendered);

		const auto allocations = renderer.persistentAllocations();
		EXPECT_GT(allocations, 0uLL);
		for (auto round = 0uL; round < 4uL; ++round) {
			EXPECT_TRUE(render(targetKey, 64uL, frame++).rendered);
			EXPECT_TRUE(render(otherKey, 128uL, frame++).rendered);
		}

		EXPECT_EQ(renderer.persistentAllocations(), allocations);

		onFiber([&] { renderer.release(targetKey); });
		EXPECT_TRUE(render(otherKey, 128uL, frame++).rendered);
		EXPECT_EQ(renderer.persistentAllocations(), allocations);
	}

	TEST_F(GraphRendererGpu, SharedReplacementWaitsForAnotherTargetsFrame) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		const auto otherKey = engine::render::generate_render_target_key();
		const auto thirdKey = engine::render::generate_render_target_key();
		const Settings first { .hash = 1uLL };
		const Settings second { .hash = 2uLL };

		// both graphs compile up front, so no frame below waits on one; they differ in the device-scoped `lut`
		declared = 0uL;
		lutBytes = 256uLL;
		// a compile declares each block twice: once to rank it, once into the graph
		renderer.prewarm(features, first);
		EXPECT_TRUE(eventually(declared, 2uL));

		lutBytes = 512uLL;
		renderer.prewarm(features, second);
		EXPECT_TRUE(eventually(declared, 4uL));

		ASSERT_EQ(renderer.compiles(), 2uLL);

		const auto render = [&](const engine::render::RenderTargetKey key_, const Settings settings_, const u64 frame_) {
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			device()->graphicsQueue()->extract();
			onFiber(
				[&] {
					result = renderer.frame(FrameTarget { .key = key_, .extent = extentOf(64uL), .slot = 0uL }, features, settings_, frame_, SwitchState {}, ImportMap {});
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		u64 frame = 0uLL;
		const auto renderedOnce = [&](const engine::render::RenderTargetKey key_, const Settings settings_) {
			while (std::chrono::steady_clock::now() < deadline) {
				if (render(key_, settings_, frame++).rendered) {
					return true;
				}
			}

			return false;
		};
		ASSERT_TRUE(renderedOnce(targetKey, first));
		const auto beforeOthers = renderer.persistentLive();

		// the gate holds every later submit on the queue, so the next frames stay in flight until it is signalled
		driver::vk::VkTimeline gate { device()->vkDevice() };
		const std::array waits { vk::SemaphoreSubmitInfo { gate.semaphore(), 1uLL, vk::PipelineStageFlagBits2::eAllCommands } };
		driver::vk::submit2(device()->graphicsQueue()->vkQueue(), {}, waits, {});

		// target 2 renders the old `lut` and stays in flight; target 1 then swaps to the graph that replaces it
		ASSERT_TRUE(render(otherKey, first, frame++).rendered);
		const auto inFlight = renderer.persistentLive();
		EXPECT_EQ(inFlight, beforeOthers + 1uLL);
		ASSERT_TRUE(render(targetKey, second, frame++).rendered);
		// the new `lut` is allocated; the old one lives on in the deferred queue
		EXPECT_EQ(renderer.persistentLive(), inFlight + 1uLL);

		// a later frame drains the queue only up to values the GPU reached, which the gate keeps from happening
		ASSERT_TRUE(render(thirdKey, second, frame++).rendered);
		const auto held = renderer.persistentLive();
		EXPECT_EQ(held, inFlight + 2uLL);

		// release refuses while a frame of the target runs: its slot is still in flight, so the frame waits in `retire`
		std::atomic<u32> running { 0uL };
		device()->graphicsQueue()->extract();
		onFiber([&] { (void)renderer.frame(FrameTarget { .key = thirdKey, .extent = extentOf(64uL), .slot = 0uL }, features, second, frame++, SwitchState {}, ImportMap {}); ++running; });
		// the frame parks in `retire` on the gated value, so once it counts as running it stays running
		// shortcut: predicate spins on non-atomic state stay hand-rolled, `eventually` only counts atomics; generalise when a third caller appears
		const auto runDeadline = std::chrono::steady_clock::now() + testDeadline;
		while (renderer.running(thirdKey) == 0uL && std::chrono::steady_clock::now() < runDeadline) {
			std::this_thread::yield();
		}

		if (renderer.running(thirdKey) != 1uL) {
			// open the gate first, or teardown waits on the held frames forever
			device()->vkDevice().signalSemaphore(vk::SemaphoreSignalInfo { gate.semaphore(), 1uLL });
			FAIL() << "the frame of target 3 never started";
		}

		EXPECT_THROW(renderer.release(thirdKey), std::logic_error);

		device()->vkDevice().signalSemaphore(vk::SemaphoreSignalInfo { gate.semaphore(), 1uLL });
		ASSERT_TRUE(eventually(running, 1uL));

		// with the frames done, the old `lut` is freed by a later frame
		const auto drainDeadline = std::chrono::steady_clock::now() + testDeadline;
		while (renderer.persistentLive() >= held && std::chrono::steady_clock::now() < drainDeadline) {
			(void)render(thirdKey, second, frame++);
		}

		const auto drained = renderer.persistentLive();
		EXPECT_EQ(drained, held - 1uLL);

		// releasing a target frees its own persistents, not the shared ones
		onFiber([&] { renderer.release(targetKey); });
		const auto releaseDeadline = std::chrono::steady_clock::now() + testDeadline;
		while (renderer.persistentLive() >= drained && std::chrono::steady_clock::now() < releaseDeadline) {
			std::this_thread::yield();
		}

		EXPECT_EQ(renderer.persistentLive(), drained - 1uLL);
	}

	TEST_F(GraphRendererGpu, ReplacedPersistentFreedAfterValueCompletes) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		const Settings first { .hash = 1uLL };
		const Settings second { .hash = 2uLL };

		declared = 0uL;
		lutBytes = 256uLL;
		renderer.prewarm(features, first);
		EXPECT_TRUE(eventually(declared, 2uL));
		lutBytes = 512uLL;
		renderer.prewarm(features, second);
		EXPECT_TRUE(eventually(declared, 4uL));
		// `declared` counts declares, not finished compiles: a frame before the cache holds `second` keeps rendering `first`
		const auto compileDeadline = std::chrono::steady_clock::now() + testDeadline;
		while (not (renderer.ready(features, first) && renderer.ready(features, second)) && std::chrono::steady_clock::now() < compileDeadline) {
			std::this_thread::yield();
		}
		ASSERT_TRUE(renderer.ready(features, first) && renderer.ready(features, second)) << "the graphs never compiled";

		const auto render = [&](const Settings settings_, const u64 frame_) {
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			device()->graphicsQueue()->extract();
			onFiber([&] { result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, settings_, frame_, SwitchState {}, ImportMap {}); ++done; });
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		u64 frame = 0uLL;
		const auto initial = render(first, frame++);
		ASSERT_TRUE(initial.rendered);

		const auto retire = device()->graphicsQueue()->retire();
		std::atomic<u64> tagSeen { 0uLL };
		std::atomic<u64> completedSeen { 0uLL };
		retire->observe([&](const u64 tag_, const u64 completed_) { tagSeen = tag_; completedSeen = completed_; });

		const auto live = renderer.persistentLive();
		const auto swapped = render(second, frame++);
		ASSERT_TRUE(swapped.rendered);
		ASSERT_NE(swapped.key, initial.key) << "the frame did not swap to the second graph";
		// the new `lut` is allocated, the old one waits in the retire queue
		EXPECT_EQ(renderer.persistentLive(), live + 1uLL);

		device()->graphicsQueue()->vkQueue().waitIdle();
		// one extract can run before the replaced value reaches the retire queue; extract until the observer saw the swapped frame
		const auto retireDeadline = std::chrono::steady_clock::now() + testDeadline;
		do {
			device()->graphicsQueue()->extract();
		} while (tagSeen.load() < swapped.value && std::chrono::steady_clock::now() < retireDeadline);
		EXPECT_EQ(renderer.persistentLive(), live);
		EXPECT_GE(tagSeen.load(), swapped.value);
		EXPECT_GE(completedSeen.load(), tagSeen.load());
		retire->observe({});
	}

	TEST_F(GraphRendererGpu, DestroyedRendererDrainsOnlyItsEntries) {
		const Settings first { .hash = 1uLL };
		const Settings second { .hash = 2uLL };
		auto a = make_uptr<GraphRenderer>(Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source);
		auto b = make_uptr<GraphRenderer>(Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source);

		declared = 0uL;
		// the compile reads `lutBytes` asynchronously, so each prewarm finishes before the next changes it
		u32 expected = 0uL;
		for (auto* renderer : { a.get(), b.get() }) {
			lutBytes = 256uLL;
			renderer->prewarm(features, first);
			EXPECT_TRUE(eventually(declared, expected += 2uL));
			lutBytes = 512uLL;
			renderer->prewarm(features, second);
			EXPECT_TRUE(eventually(declared, expected += 2uL));
		}

		const auto retire = device()->graphicsQueue()->retire();
		const auto pending = [&] { return retire->deferred() - retire->ran(); };
		const auto base = pending();

		const auto replace = [&](ref<GraphRenderer> renderer_) {
			u64 frame = 0uLL;
			for (const auto& settings : { first, second }) {
				const auto deadline = std::chrono::steady_clock::now() + testDeadline;
				for (auto rendered = false; not rendered && std::chrono::steady_clock::now() < deadline;) {
					std::atomic<u32> done { 0uL };
					onFiber([&] { rendered = renderer_.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, settings, frame++, SwitchState {}, ImportMap {}).rendered; ++done; });
					EXPECT_TRUE(eventually(done, 1uL));
				}
			}
		};
		replace(*a);
		replace(*b);

		EXPECT_EQ(pending() - base, 2uLL);
		a.reset();
		EXPECT_EQ(pending() - base, 1uLL);
	}

	TEST_F(GraphRendererGpu, MissingPipelineSkipsPass) {
		BlockRegistry fxRegistry {};
		auto fx = make_uptr<EffectBlock2>();
		ASSERT_TRUE(fxRegistry.add(std::move(fx)).has_value());
		HeldPipelines pipelines {};
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, fxRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines
		};

		// the graph renders without the pass while its pipeline is missing, and never compiles one on the frame
		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		EXPECT_EQ(frames.back().skipped, 1uL);
		EXPECT_EQ(pipelines.prepares.load(), 1uL);

		pipelines.held = false;
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		EXPECT_EQ(frames.back().skipped, 0uL);
		EXPECT_EQ(renderer.compiles(), 1uLL);
		EXPECT_EQ(pipelines.prepares.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, PrepareGetsPassState) {
		BlockRegistry cubeRegistry {};
		ASSERT_TRUE(cubeRegistry.add(make_uptr<CubeBlock>()).has_value());
		DescSource pipelines {};
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, cubeRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines
		};

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));

		std::lock_guard guard { pipelines.lock };
		ASSERT_EQ(pipelines.descs.size(), 1uz);
		EXPECT_EQ(pipelines.descs.front().state.viewMask, 0x3FuL);
		EXPECT_EQ(pipelines.descs.front().state.colorFormats, Vector<engine::graphics::TextureFormat> { engine::graphics::TextureFormat::eR16G16Sfloat });
	}

	TEST_F(GraphRendererGpu, SkippedWriterLeavesEClearPersistentUnwritten) {
		BlockRegistry fxRegistry {};
		auto fx = make_uptr<EffectBlock2>();
		ASSERT_TRUE(fxRegistry.add(std::move(fx)).has_value());
		HeldPipelines pipelines {};
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, fxRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines
		};

		// fxColor is eClear and only written by the skipped pass: it stays unwritten, so the next frame clears it again
		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_EQ(frames.back().skipped, 1uL);
		EXPECT_EQ(renderer.persistentWritten(), 0uLL);

		// shortcut: nothing executes a clear before 12.2c, so "cleared again" is the still-unwritten state a later skipped frame sees
		const auto before = frames.size();
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [&](const auto& r_) { return r_.rendered && frames.size() > before; }));
		ASSERT_EQ(frames.back().skipped, 1uL);
		EXPECT_EQ(renderer.persistentWritten(), 0uLL);

		pipelines.held = false;
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_EQ(frames.back().skipped, 0uL);
		EXPECT_EQ(renderer.persistentWritten(), 1uLL);
	}

	TEST_F(GraphRendererGpu, BoundBodyRunsForReadyPassAndNotForSkippedOne) {
		bodyRuns = 0uL;
		BlockRegistry fxRegistry {};
		auto fx = make_uptr<EffectBlock2>();
		ASSERT_TRUE(fxRegistry.add(std::move(fx)).has_value());
		HeldPipelines pipelines {};
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, fxRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines
		};

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_EQ(frames.back().skipped, 1uL);
		EXPECT_EQ(bodyRuns.load(), 0uL);

		pipelines.held = false;
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_EQ(frames.back().skipped, 0uL);
		EXPECT_EQ(bodyRuns.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, HistoryReadIsInvalidOnFrameZeroAndValidAfter) {
		bodyRuns = 0uL;
		validSeen.clear();
		BlockRegistry historyRegistry {};
		ASSERT_TRUE(historyRegistry.add(make_uptr<HistoryBlock>()).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, historyRegistry, GraphPolicy {}, device(), *_scheduler, source };

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [&](const auto&) { return bodyRuns.load() >= 2uL; }));

		// a resize reallocates both target-relative resources
		ASSERT_TRUE(pump(renderer, 128uL, Settings {}, frames, [&](const auto&) { return bodyRuns.load() >= 3uL; }));

		std::lock_guard guard { validLock };
		ASSERT_GE(validSeen.size(), 3uz);
		EXPECT_EQ(validSeen[0], std::make_pair(false, false));
		EXPECT_EQ(validSeen[1], std::make_pair(true, true));
		EXPECT_EQ(validSeen[2], std::make_pair(false, false));
	}

	namespace {
		ResourceHandle importHandle {};

		class ImportBody final :
			public PassBody {
		public:
			void record(ref<PassContext> context_) override {
				++bodyRuns;
			}
		};

		/** One fixed persistent buffer written by a pass with the given run policy; `trigger` adds an imported buffer. */
		class PolicyBlock final :
			public EffectBlock {
		public:
			RunPolicy policy;
			bool trigger;

			PolicyBlock(const RunPolicy policy_, const bool trigger_) :
				policy(policy_),
				trigger(trigger_) {}

			[[nodiscard]] StringView name() const noexcept override {
				return "policy";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const SizeRule fixed { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F };
				const auto out = builder_.resource(
					"keepBuf",
					BufferDesc { .size = fixed },
					Lifetime::ePersistent,
					Unwritten::eKeepLast,
					RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite }
				);
				if (trigger) {
					auto pass = builder_.pass<ImportBody>("keep");
					const auto trig = builder_.import(
						"trig", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
					);
					importHandle = trig;
					pass.reads(trig, Access::eStorageRead).runs(policy, trig);
					pass.writes(out, Access::eStorageWrite);
				} else {
					builder_.pass<CountBody>("keep").runs(policy).writes(out, Access::eStorageWrite);
				}

				builder_.slot(slot("lighting")).contributes(out);
			}
		};
	}

	TEST_F(GraphRendererGpu, OnceUntilInvalidatedRunsOnce) {
		bodyRuns = 0uL;
		BlockRegistry policyRegistry {};
		ASSERT_TRUE(policyRegistry.add(make_uptr<PolicyBlock>(RunPolicy::eOnceUntilInvalidated, false)).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, policyRegistry, GraphPolicy {}, device(), *_scheduler, source };

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		ASSERT_EQ(bodyRuns.load(), 1uL);
		for (auto i = 0; i < 3; ++i) {
			ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered; }));
		}

		EXPECT_EQ(bodyRuns.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, ImportedBufferWithoutEnoughSizeThrows) {
		bodyRuns = 0uL;
		BlockRegistry policyRegistry {};
		ASSERT_TRUE(policyRegistry.add(make_uptr<PolicyBlock>(RunPolicy::eOnChange, true)).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, policyRegistry, GraphPolicy {}, device(), *_scheduler, source };

		HostBuffer a { device(), 256uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		const auto throwsFor = [&](const u64 size_, const std::string_view expected_) {
			// the first frames only compile; the check runs once the graph is active
			auto threw = false;
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			for (auto frame = 0uLL; not threw && std::chrono::steady_clock::now() < deadline; ++frame) {
				std::atomic<u32> done { 0uL };
				std::atomic<bool> caught { false };
				onFiber(
					[&] {
						try {
							ImportMap imports {};
							imports.emplace("trig", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { a.buffer.buffer }, .size = size_ }, 1uLL });
							std::ignore = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame, SwitchState {}, std::move(imports));
						} catch (const std::invalid_argument& error_) {
							caught = std::string_view { error_.what() }.contains(expected_);
						}

						++done;
					}
				);
				if (not eventually(done, 1uL)) {
					break;
				}

				threw = caught.load();
				std::this_thread::yield();
			}

			return threw;
		};

		EXPECT_TRUE(throwsFor(0uLL, "must supply its size"));
		EXPECT_TRUE(throwsFor(128uLL, "smaller than its declared size"));
	}

	TEST_F(GraphRendererGpu, OnChangeRerunsOnNewIdentityAndImportsResolve) {
		bodyRuns = 0uL;
		BlockRegistry policyRegistry {};
		ASSERT_TRUE(policyRegistry.add(make_uptr<PolicyBlock>(RunPolicy::eOnChange, true)).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, policyRegistry, GraphPolicy {}, device(), *_scheduler, source };

		HostBuffer a { device(), 256uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		const auto frame = [&](const u64 identity_) {
			ImportMap imports {};
			imports.emplace("trig", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { a.buffer.buffer }, .size = 256uLL }, identity_ });
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			onFiber([&] { result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, 0uLL, SwitchState {}, imports); ++done; });
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not frame(1uLL).rendered && std::chrono::steady_clock::now() < deadline) {}

		EXPECT_EQ(bodyRuns.load(), 1uL);

		(void)frame(1uLL);
		EXPECT_EQ(bodyRuns.load(), 1uL);
		(void)frame(2uLL);
		EXPECT_EQ(bodyRuns.load(), 2uL);
		(void)frame(1uLL);
		EXPECT_EQ(bodyRuns.load(), 2uL);

		// the missing import fails the frame instead of recording against nothing
		std::atomic<u32> threw { 0uL };
		onFiber([&] {
			try {
				(void)renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, 0uLL, SwitchState {}, ImportMap {});
			} catch (const std::invalid_argument&) {
				++threw;
			}
		});
		EXPECT_TRUE(eventually(threw, 1uL));

		// the target stays drivable: the next frame with the import supplied renders
		const auto resume = std::chrono::steady_clock::now() + testDeadline;
		auto rendered = false;
		while (not rendered && std::chrono::steady_clock::now() < resume) {
			rendered = frame(1uLL).rendered;
		}

		EXPECT_TRUE(rendered);
	}

	TEST_F(GraphRendererGpu, ThrowingFrameStillConsumesSync) {
		bodyRuns = 0uL;
		BlockRegistry policyRegistry {};
		ASSERT_TRUE(policyRegistry.add(make_uptr<PolicyBlock>(RunPolicy::eOnChange, true)).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, policyRegistry, GraphPolicy {}, device(), *_scheduler, source };

		HostBuffer a { device(), 256uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		const auto frame = [&](ref<const ImportMap> imports_, ref<const FrameSync> sync_) {
			std::atomic<u32> done { 0uL };
			bool threw = false;
			FrameResult result {};
			onFiber(
				[&] {
					try {
						result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, 0uLL, SwitchState {}, imports_, sync_);
					} catch (const std::invalid_argument&) {
						threw = true;
					}

					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return std::pair { result, threw };
		};
		ImportMap imports {};
		imports.emplace("trig", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { a.buffer.buffer }, .size = 256uLL }, 1uLL });
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not frame(imports, noSync).first.rendered && std::chrono::steady_clock::now() < deadline) {}

		const auto acquired = device()->vkDevice().createSemaphore({});
		submitEmpty(nullptr, acquired);
		const FrameSync sync { .waits = { acquired }, .waitStages = {}, .signals = {} };
		EXPECT_TRUE(frame(ImportMap {}, sync).second);
		// signalling again is valid only when the throwing frame consumed the first signal
		submitEmpty(nullptr, acquired);
		submitEmpty(acquired, nullptr);
		device()->graphicsQueue()->vkQueue().waitIdle();
		device()->vkDevice().destroySemaphore(acquired);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, IdentityEntriesEvictAfterDelay) {
		bodyRuns = 0uL;
		BlockRegistry policyRegistry {};
		ASSERT_TRUE(policyRegistry.add(make_uptr<PolicyBlock>(RunPolicy::eOnChange, true)).has_value());
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, policyRegistry, GraphPolicy { .transientReleaseDelayFrames = 2 }, device(), *_scheduler, source
		};

		HostBuffer a { device(), 256uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		u64 number = 0uLL;
		const auto frame = [&](const u64 identity_) {
			ImportMap imports {};
			imports.emplace("trig", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { a.buffer.buffer }, .size = 256uLL }, identity_ });
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			device()->graphicsQueue()->extract();
			onFiber([&] { result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, number++, SwitchState {}, imports); ++done; });
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not frame(1uLL).rendered && std::chrono::steady_clock::now() < deadline) {}

		(void)frame(2uLL);
		const auto before = renderer.persistentLive();
		// identity 1 was not acquired for more than the delay: it leaves the live set once the timeline reached its release
		const auto evicted = std::chrono::steady_clock::now() + testDeadline;
		while (renderer.persistentLive() >= before && std::chrono::steady_clock::now() < evicted) {
			(void)frame(2uLL);
		}

		EXPECT_LT(renderer.persistentLive(), before);

		// the evicted entry is unwritten again, so identity 1 runs its body once more
		const auto runs = bodyRuns.load();
		(void)frame(1uLL);
		EXPECT_EQ(bodyRuns.load(), runs + 1uL);
	}

	TEST_F(GraphRendererGpu, SwitchToggleCostsNothing) {
		leftRuns = 0uL;
		rightRuns = 0uL;
		BlockRegistry fogRegistry {};
		ASSERT_TRUE(fogRegistry.add(make_uptr<FogBlock>()).has_value());
		HeldPipelines pipelines {};
		pipelines.held = false;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, fogRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines };

		u64 frame = 0uLL;
		const auto render = [&](const u32 branch_, const std::string_view name_ = "fog") {
			SwitchState state {};
			state.select(name_, branch_);
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			onFiber([&] { result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame++, state, ImportMap {}); ++done; });
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not render(0uL).rendered && std::chrono::steady_clock::now() < deadline) {}

		ASSERT_TRUE(render(1uL).rendered);
		ASSERT_TRUE(render(0uL).rendered);

		const auto before = renderer.counters();
		EXPECT_GT(before.pipelineCreations, 0uLL);
		leftRuns = 0uL;
		rightRuns = 0uL;
		for (auto at = 0uL; at < 120uL; ++at) {
			EXPECT_TRUE(render(at % 2uL).rendered);
		}

		const auto after = renderer.counters();
		EXPECT_EQ(after.compiles, before.compiles);
		EXPECT_EQ(after.pipelineCreations, before.pipelineCreations);
		EXPECT_EQ(after.allocations, before.allocations);
		EXPECT_EQ(leftRuns.load(), 60uL);
		EXPECT_EQ(rightRuns.load(), 60uL);
	}

	TEST_F(GraphRendererGpu, OutOfRangeBranchRendersBranchZeroAndUnknownNameChangesNothing) {
		leftRuns = 0uL;
		rightRuns = 0uL;
		BlockRegistry fogRegistry {};
		ASSERT_TRUE(fogRegistry.add(make_uptr<FogBlock>()).has_value());
		HeldPipelines pipelines {};
		pipelines.held = false;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, fogRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines };

		u64 frame = 0uLL;
		const auto render = [&](const std::string_view name_, const u32 branch_) {
			SwitchState state {};
			state.select(name_, branch_);
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			onFiber([&] { result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame++, state, ImportMap {}); ++done; });
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not render("fog", 0uL).rendered && std::chrono::steady_clock::now() < deadline) {}

		leftRuns = 0uL;
		rightRuns = 0uL;

		EXPECT_TRUE(render("fog", 1uL).rendered);
		EXPECT_EQ(rightRuns.load(), 1uL);
		// assertd panics on an out-of-range branch in debug builds; the fallback is checked where it is a no-op
#if not (defined(_DEBUG) && not defined(NDEBUG))
		EXPECT_TRUE(render("fog", 7uL).rendered);
		EXPECT_EQ(leftRuns.load(), 1uL);
#endif
		const auto left = leftRuns.load();
		EXPECT_TRUE(render("nope", 1uL).rendered);
		EXPECT_EQ(leftRuns.load(), left + 1uL);
		EXPECT_EQ(rightRuns.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, OldGraphKeepsRenderingWhileRecompiling) {
		BlockRegistry fxRegistry {};
		auto fx = make_uptr<EffectBlock2>();
		const auto effectRef = fx->effect;
		ASSERT_TRUE(fxRegistry.add(std::move(fx)).has_value());
		HeldPipelines pipelines {};
		pipelines.held = false;
		// an authored stage has no lowered interface; the source derives it from the module
		auto interfaces = pipelines.interfacesOf(effectRef, Specialisation {});
		ASSERT_TRUE(interfaces.has_value());
		ASSERT_EQ(interfaces->size(), 1uz);
		EXPECT_EQ(interfaces->front().stage, ir::EntryKind::eVertex);
		GraphRenderer renderer {
			Shape { "forward", { slot("lighting") } }, fxRegistry, GraphPolicy {}, device(), *_scheduler, pipelines, &pipelines
		};

		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto& r_) { return r_.rendered && r_.skipped == 0uL; }));

		// the frame's features differ from the compiled graph's: its pipelines are still the ones that were prepared
		const FeatureSet other { feature("sceneView"), feature("shadows") };
		holdCompile = true;
		const auto before = frames.size();
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [&](const auto&) { return frames.size() >= before + 5uz; }, &other));
		for (auto i = before; i < frames.size(); ++i) {
			EXPECT_TRUE(frames[i].rendered);
			EXPECT_EQ(frames[i].skipped, 0uL);
		}

		holdCompile = false;
	}

	TEST_F(GraphRendererGpu, PrewarmCompilesAhead) {
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };

		renderer.prewarm(features, Settings {});
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (not renderer.ready(features, Settings {}) && std::chrono::steady_clock::now() < deadline) {
			std::this_thread::yield();
		}

		ASSERT_TRUE(renderer.ready(features, Settings {}));

		// the first frame already renders the prewarmed graph and compiles nothing
		std::vector<FrameResult> frames {};
		ASSERT_TRUE(pump(renderer, 64uL, Settings {}, frames, [](const auto&) { return true; }));
		EXPECT_TRUE(frames.front().rendered);
		EXPECT_EQ(renderer.compiles(), 1uLL);
	}

	TEST_F(GraphRendererGpu, RegistryDrivesTargetsThroughTheDriverInterface) {
		auto drivers = makeGraphRenderers(device(), *_scheduler, defaultGraphRendererSpecs(), std::filesystem::path {});
		ASSERT_EQ(drivers.size(), 2uz);
		EXPECT_EQ(drivers[0].first, "Scene-Renderer"sv);
		EXPECT_EQ(drivers[1].first, "Editor-Viewport-Renderer"sv);

		const auto driver = drivers[1].second;
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		bool rendered = false;
		while (not rendered && std::chrono::steady_clock::now() < deadline) {
			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					auto request = engine::render::FrameRequest { .targetKey = targetKey, .extent = math::uivec2 { 64uL, 64uL }, .frame = 0uLL };
					rendered = driver->frame(request);
					++done;
				}
			);
			ASSERT_TRUE(eventually(done, 1uL));
		}

		EXPECT_TRUE(rendered);
		driver->release(targetKey);
	}

	TEST_F(GraphRendererGpu, ReleaseHookRunsOnceAfterRelease) {
		std::atomic<u32> released { 0uL };
		auto specs = defaultGraphRendererSpecs();
		specs[1].release = [&released, key = targetKey](const engine::render::RenderTargetKey targetKey_) {
			EXPECT_TRUE(targetKey_ == key);
			++released;
		};
		auto drivers = makeGraphRenderers(device(), *_scheduler, std::move(specs), std::filesystem::path {});
		auto driver = drivers[1].second;

		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		bool rendered = false;
		while (not rendered && std::chrono::steady_clock::now() < deadline) {
			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					auto request = engine::render::FrameRequest { .targetKey = targetKey, .extent = math::uivec2 { 64uL, 64uL }, .frame = 0uLL };
					rendered = driver->frame(request);
					++done;
				}
			);
			ASSERT_TRUE(eventually(done, 1uL));
		}

		ASSERT_TRUE(rendered);
		EXPECT_EQ(released.load(), 0uL);

		driver->release(targetKey);
		EXPECT_EQ(released.load(), 0uL);

		driver.reset();
		drivers.clear();
		EXPECT_EQ(released.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, ReleaseFromAnotherThreadRunsHookOnTheFrameThread) {
		std::atomic<u32> released { 0uL };
		std::thread::id hookThread {};
		std::thread::id frameThread {};
		bool hookOnFrameThread = false;
		auto specs = defaultGraphRendererSpecs();
		specs[1].release = [&, key = targetKey](const engine::render::RenderTargetKey targetKey_) {
			EXPECT_TRUE(targetKey_ == key);
			hookThread = std::this_thread::get_id();
			hookOnFrameThread = hookThread == frameThread;
			++released;
		};
		auto drivers = makeGraphRenderers(device(), *_scheduler, std::move(specs), std::filesystem::path {});
		const auto driver = drivers[1].second;

		const auto runFrame = [&] {
			std::atomic<u32> done { 0uL };
			onFiber(
				[&] {
					frameThread = std::this_thread::get_id();
					auto request = engine::render::FrameRequest { .targetKey = targetKey, .extent = math::uivec2 { 64uL, 64uL }, .frame = 0uLL };
					std::ignore = driver->frame(request);
					++done;
				}
			);
			return eventually(done, 1uL);
		};

		ASSERT_TRUE(runFrame());
		std::thread releaser { [&] { driver->release(targetKey); } };
		const auto releaserId = releaser.get_id();
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		while (released.load() == 0uL && std::chrono::steady_clock::now() < deadline) {
			ASSERT_TRUE(runFrame());
		}

		releaser.join();
		ASSERT_TRUE(runFrame());

		EXPECT_EQ(released.load(), 1uL);
		EXPECT_TRUE(hookOnFrameThread);
		EXPECT_NE(hookThread, releaserId);
	}

	namespace {
		/** Throws on the first frame, so the target's overlap guard must not stay set. */
		class ThrowingDriver final :
			public engine::render::FrameDriver {
		public:
			std::atomic<u32> calls { 0uL };

			bool frame(ref<engine::render::FrameRequest>) override {
				if (calls++ == 0uL) {
					throw std::runtime_error { "frame failed" };
				}

				return true;
			}

			void release(engine::render::RenderTargetKey) override {}
		};

		/** Keeps the request a frame received, so a test can check what the target handed over. */
		class RecordingDriver final :
			public engine::render::FrameDriver {
		public:
			std::atomic<u32> calls { 0uL };
			engine::render::FrameRequest last { .targetKey = engine::render::generate_render_target_key() };
			Vector<engine::render::RenderTargetKey> released {};

			bool frame(ref<engine::render::FrameRequest> request_) override {
				++calls;
				last = request_;
				return true;
			}

			void release(const engine::render::RenderTargetKey targetKey_) override {
				released.push_back(targetKey_);
			}
		};

		/** Two device images without a surface; acquire hands them out in turn and counts the presents. */
		class FakeSwapchain final :
			public engine::graphics::Swapchain {
		public:
			bool acquirable = true;
			/* waits the present semaphores like a real present does; only a driver that signals them may set it */
			bool consumes = false;
			u32 acquires = 0uL;
			u32 presents = 0uL;
			Vector<vk::Semaphore> lastWaits {};
			Vector<u64> waitCounts {};

			explicit FakeSwapchain(ref<const sptr<engine::graphics::Device>> device_) {
				_device = device_;
				_format = engine::graphics::TextureFormat::eR8G8B8A8Unorm;
				_extent = math::uivec2 { 8uL, 8uL };
				const auto* const factory = engine::graphics::TextureFactory::get();
				for (u32 i = 0uL; i < 2uL; ++i) {
					auto texture = factory->build(
						{
							math::uivec3 { 8uL, 8uL, 1uL }, _format, 1uL, engine::graphics::TextureType::e2d,
							vk::ImageAspectFlagBits::eColor, vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
							vk::MemoryPropertyFlagBits::eDeviceLocal, vk::SharingMode::eExclusive
						}
					);
					factory->buildView(texture, { .layers = { 0L, 1L }, .type = engine::graphics::TextureType::e2d, .mipLevels = { 0L, 1L } });
					_images.push_back({ .image = make_smr<engine::graphics::Texture>(std::move(texture)) });
				}
			}

			void destroy() override {}

			[[nodiscard]] s64 imageCount() const noexcept override {
				return static_cast<s64>(_images.size());
			}

			bool acquireNext(ref<s64> idx_, ref<smr<engine::graphics::Texture>> image_, ref<vk::Semaphore> signal_) override {
				if (not acquirable) {
					return false;
				}

				idx_ = static_cast<s64>(acquires++ % 2uL);
				image_ = _images[static_cast<u64>(idx_)].image;
				signal_ = nullptr;
				return true;
			}

			vk::Result presentNext(u64) override {
				++presents;
				return vk::Result::eSuccess;
			}

			vk::Result presentNext(u64, ref<const Vector<vk::Semaphore>> waits_) override {
				++presents;
				lastWaits = waits_;
				waitCounts.push_back(waits_.size());
				if (consumes && not waits_.empty()) {
					FrameSync sync { .waits = waits_, .waitStages = {}, .signals = {} };
					concurrent::SpinLock submit { _device->graphicsQueue()->submitMutex() };
					sync.submit(_device->graphicsQueue()->vkQueue());
				}

				return vk::Result::eSuccess;
			}

			bool consumeNext(ref<smr<engine::graphics::Texture>>, ref<vk::Semaphore>, ref<Vector<vk::Semaphore>>) override {
				return false;
			}
		};
	}

	TEST_F(GraphRendererGpu, ThrowingFrameLeavesTargetDrivable) {
		auto driver = make_smr<ThrowingDriver>();
		const auto* raw = driver.get();
		engine::graphics::RenderTarget target { device(), std::move(driver) };
		auto swapchain = make_smr<FakeSwapchain>(device());
		const auto* chain = swapchain.get();
		ASSERT_TRUE(target.transitionToTarget(std::move(swapchain)).has_value());

		std::atomic<u32> done { 0uL };
		bool thrown = false;
		bool second = false;
		onFiber(
			[&] {
				try {
					(void)target.drive(0uLL);
				} catch (const std::runtime_error&) {
					thrown = true;
				}

				second = target.drive(1uLL);
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		EXPECT_TRUE(thrown);
		EXPECT_TRUE(second);
		EXPECT_EQ(raw->calls.load(), 2uL);
		// the throwing frame still presents its image
		EXPECT_EQ(chain->presents, 2uL);
	}

	TEST_F(GraphRendererGpu, SetupOfDrivenTargetNeedsNoLegacyRenderer) {
		auto driver = make_smr<RecordingDriver>();
		const auto* raw = driver.get();
		engine::graphics::RenderTarget target { device(), std::move(driver) };
		ASSERT_TRUE(target.transitionToTarget(make_smr<FakeSwapchain>(device())).has_value());
		target.transitionToSceneView(make_smr<engine::graphics::scene::SceneView>(nullptr, nullptr));

		// the window manager and the editor viewport set up every target, driven or not
		target.setup();
		EXPECT_TRUE(target.ready());

		std::atomic<u32> done { 0uL };
		bool rendered = false;
		onFiber(
			[&] {
				rendered = target.drive(0uLL);
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		EXPECT_TRUE(rendered);
		EXPECT_EQ(raw->calls.load(), 1uL);
	}

	TEST_F(GraphRendererGpu, TargetAtReusedAddressGetsItsOwnKey) {
		auto driver = make_smr<RecordingDriver>();
		auto* const raw = driver.get();
		auto target = Opt<engine::graphics::RenderTarget> {};

		// empty on a timeout, so the caller stops before it frees a target the fiber may still drive
		const auto keyOfDrive = [&] -> Opt<engine::render::RenderTargetKey> {
			target->transitionToTarget(make_smr<FakeSwapchain>(device())).value();
			auto done = std::atomic<u32> { 0uL };
			onFiber(
				[&] {
					(void)target->drive(0uLL);
					++done;
				}
			);
			if (not eventually(done, 1uL)) {
				return None;
			}

			return SomeVal<engine::render::RenderTargetKey>(raw->last.targetKey);
		};

		target.emplace(device(), smr<engine::render::FrameDriver> { smr<RecordingDriver> { driver } });
		const auto* const address = std::addressof(*target);
		const auto first = keyOfDrive();
		ASSERT_TRUE(first.has_value());
		target.reset();

		// the same storage: a key taken from the address would meet the release still queued for the first target
		target.emplace(device(), smr<engine::render::FrameDriver> { smr<RecordingDriver> { driver } });
		ASSERT_EQ(std::addressof(*target), address);
		const auto second = keyOfDrive();
		ASSERT_TRUE(second.has_value());
		target.reset();

		EXPECT_NE(*first, *second);
		EXPECT_EQ(raw->released, (Vector<engine::render::RenderTargetKey> { *first, *second }));
	}

	namespace {
		/** Clears the imported `target` to (0, 1, 0, 1) over the fake swapchain's 8x8. */
		class ClearTargetBody final :
			public PassBody {
		public:
			explicit ClearTargetBody(const ResourceHandle image_) :
				image(image_) {}

			ResourceHandle image;

			void record(ref<PassContext> context_) override {
				const auto colors = std::array {
					::hg::engine::render::cmd::RenderingAttachment {
						whole(image),
						vk::ImageLayout::eColorAttachmentOptimal,
						vk::AttachmentLoadOp::eClear,
						vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearColorValue { std::array { 0.F, 1.F, 0.F, 1.F } } }
					}
				};
				context_.beginRendering(::hg::engine::render::cmd::RenderingInfo {
					.colors = colors,
					.area = vk::Rect2D { { 0L, 0L }, { 8uL, 8uL } }
				});
				context_.commands().endRendering();
			}
		};

		/** One pass writing the imported swapchain image, which rests sampled like a viewport image. */
		class ClearTargetBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "clear-target";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto target = builder_.import(
					"target",
					ImageDesc {
						.format = vk::Format::eR8G8B8A8Unorm,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
						.layers = 1uL,
						.mips = 1uL,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = false
					},
					RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
				);
				builder_.pass("clearTarget", [target] { return makeBody<ClearTargetBody>(target); })
				        .kind(PassKind::eGraphics)
				        .writes(target, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(target);
			}
		};

		/** Declares a readback-lifetime resource without a readback: RG0024, so the compile returns diagnostics. */
		class StrayReadbackBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "stray-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto stray = builder_.resource(
					"stray",
					BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 16uLL } },
					Lifetime::eReadback,
					Unwritten::eError,
					RestingState { vk::ImageLayout::eUndefined, Access::eHostRead }
				);
				builder_.pass<NoBody>("copy").kind(PassKind::eTransfer).writes(stray, Access::eTransferDst);
			}
		};

		/** Throws while declaring once armed (registration declares too): the compile task reaches its catch instead of returning diagnostics. */
		class ThrowingBlock final :
			public EffectBlock {
		public:
			explicit ThrowingBlock(ref<const std::atomic_bool> armed_) noexcept :
				_armed(armed_) {}

			[[nodiscard]] StringView name() const noexcept override {
				return "throwing";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				if (_armed.load()) {
					throw std::runtime_error { "declare failed" };
				}
			}

		private:
			ref<const std::atomic_bool> _armed;
		};
	}

	TEST_F(GraphRendererGpu, FailedCompileIsCountedAndNothingIsInflight) {
		BlockRegistry strayRegistry {};
		ASSERT_TRUE(strayRegistry.add(make_uptr<StrayReadbackBlock>()).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, strayRegistry, GraphPolicy {}, device(), *_scheduler, source };

		u64 number = 0uLL;
		auto rendered = false;
		const auto frame = [&] {
			awaitOnFiber([&] { rendered = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, number++, SwitchState {}, ImportMap {}).rendered || rendered; });
		};

		// clock-free stop: no compile outstanding before and after a frame, capped by the frame count
		auto quiet = false;
		for (auto at = 0uL; at < 1'000uL && not quiet; ++at) {
			const auto before = renderer.inflightCompiles();
			frame();
			quiet = before == 0uL && renderer.inflightCompiles() == 0uL && renderer.counters().compiles != 0uLL;
		}

		ASSERT_TRUE(quiet);
		EXPECT_EQ(renderer.counters().compileFailures, 1uLL);
		EXPECT_FALSE(rendered);
		EXPECT_EQ(renderer.counters().compiles, 1uLL);

		// diagnostics keep the key requested: no retry, unlike a throwing compile
		for (auto at = 0uL; at < 64uL; ++at) {
			frame();
		}
		EXPECT_EQ(renderer.counters().compiles, 1uLL);
		EXPECT_EQ(renderer.counters().compileFailures, 1uLL);
	}

	TEST_F(GraphRendererGpu, ThrowingCompileIsCountedOncePerAttemptAndRetried) {
		BlockRegistry throwingRegistry {};
		std::atomic_bool armed { false };
		ASSERT_TRUE(throwingRegistry.add(make_uptr<ThrowingBlock>(armed)).has_value());
		armed = true;
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, throwingRegistry, GraphPolicy {}, device(), *_scheduler, source };

		u64 number = 0uLL;
		const auto frame = [&] {
			awaitOnFiber([&] { renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, number++, SwitchState {}, ImportMap {}); });
		};

		// clock-free stop: capped by frame count; only frame() starts a compile, so inflight == 0 here means counts are final
		auto settled = false;
		for (auto at = 0uL; at < 100'000uL && not settled; ++at) {
			frame();
			settled = renderer.counters().compiles >= 2uLL && renderer.inflightCompiles() == 0uL;
		}

		ASSERT_TRUE(settled);
		EXPECT_EQ(renderer.counters().compileFailures, renderer.counters().compiles);
	}

	TEST_F(GraphRendererGpu, DriveAcquiresRendersAndPresents) {
		BlockRegistry clearRegistry {};
		ASSERT_TRUE(clearRegistry.add(make_uptr<ClearTargetBlock>()).has_value());
		GraphRenderer renderer { Shape { "forward", { slot("lighting") } }, clearRegistry, GraphPolicy {}, device(), *_scheduler, source };

		// the owner's release throws once, so the drain must requeue it without failing the frame
		u32 releases = 0uL;
		auto renderedHooks = std::atomic<u32> { 0uL };
		auto driver = make_smr<GraphFrameDriver>(
			device(),
			renderer,
			features,
			Settings {},
			InputsFn {},
			[&releases](engine::render::RenderTargetKey) {
				if (++releases == 1uL) {
					throw std::runtime_error("release in flight");
				}
			},
			std::function<void(engine::render::RenderTargetKey)> {},
			[&renderedHooks](engine::render::RenderTargetKey) { ++renderedHooks; }
		);
		auto* rawDriver = driver.get();
		engine::graphics::RenderTarget target { device(), std::move(driver) };
		auto swapchain = make_smr<FakeSwapchain>(device());
		auto* chain = swapchain.get();
		chain->consumes = true;
		const auto image = chain->at(0uLL)->buffer().image();

		// a swapchain hands its images over at their resting layout; the graph imports them from there
		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
		{
			auto pool = engine::graphics::CommandPool { device()->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			for (const auto entry : { image, chain->at(1uLL)->buffer().image() }) {
				const auto rest = vk::ImageMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eNone, vk::AccessFlagBits2::eNone, vk::PipelineStageFlagBits2::eAllCommands,
					vk::AccessFlagBits2::eShaderRead, vk::ImageLayout::eUndefined, vk::ImageLayout::eShaderReadOnlyOptimal,
					vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, entry, range
				};
				cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &rest });
			}

			cmd.end();
			cmd.submitWait();
			device()->graphicsQueue()->vkQueue().waitIdle();
			cmd.release();
			pool.destroy();
		}

		ASSERT_TRUE(target.transitionToTarget(std::move(swapchain)).has_value());

		const auto driveOnce = [&] {
			std::atomic<u32> done { 0uL };
			bool rendered = false;
			onFiber(
				[&] {
					rendered = target.drive(target.nextFrame());
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return rendered;
		};

		// the first frames only compile
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		bool warm = false;
		while (not warm && std::chrono::steady_clock::now() < deadline) {
			warm = driveOnce();
		}

		ASSERT_TRUE(warm);

		const auto acquired = chain->acquires;
		const auto presented = chain->presents;
		for (auto i = 0; i < 3; ++i) {
			EXPECT_TRUE(driveOnce());
		}

		EXPECT_EQ(chain->acquires - acquired, 3uL);
		// once per rendered frame: the warm-up frame and the three above, never for a compile-only frame
		EXPECT_EQ(renderedHooks.load(), 4uL);
		ASSERT_EQ(chain->presents - presented, 3uL);
		for (const auto count : chain->waitCounts) {
			EXPECT_EQ(count, 1uLL);
		}

		device()->vkDevice().waitIdle();
		HostBuffer readback { device(), 8uLL * 8uLL * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		auto pool = engine::graphics::CommandPool { device()->graphicsQueue() };
		pool.setup();
		auto cmd = pool.make();
		cmd.begin();
		const auto barrier = vk::ImageMemoryBarrier2 {
			vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eShaderRead, vk::PipelineStageFlagBits2::eAllCommands,
			vk::AccessFlagBits2::eTransferRead, vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eTransferSrcOptimal,
			vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, image, range
		};
		cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
		const auto region = vk::BufferImageCopy {
			0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL }, vk::Offset3D {}, vk::Extent3D { 8uL, 8uL, 1uL }
		};
		cmd.vkCommandBuffer().copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, vk::Buffer { readback.buffer.buffer }, 1uL, &region);
		const auto back = vk::ImageMemoryBarrier2 {
			vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eTransferRead, vk::PipelineStageFlagBits2::eAllCommands,
			vk::AccessFlagBits2::eShaderRead, vk::ImageLayout::eTransferSrcOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, image, range
		};
		cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &back });
		cmd.end();
		cmd.submitWait();
		device()->graphicsQueue()->vkQueue().waitIdle();
		cmd.release();
		pool.destroy();

		// R8G8B8A8 (0, 255, 0, 255), little endian
		for (const auto word : readback.words()) {
			ASSERT_EQ(word, 0xFF00FF00uL);
		}

		// an unrelated key; the throwing release neither fails this frame nor gets lost
		rawDriver->release(targetKey);
		EXPECT_TRUE(driveOnce());
		EXPECT_EQ(releases, 1uL);
		EXPECT_TRUE(driveOnce());
		EXPECT_EQ(releases, 2uL);
		EXPECT_TRUE(driveOnce());
		EXPECT_EQ(releases, 2uL);

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, SwapchainRecreateKeepsOldViewsUntilRetire) {
		auto clearRegistry = BlockRegistry {};
		ASSERT_TRUE(clearRegistry.add(make_uptr<ClearTargetBlock>()).has_value());

		auto renderer = GraphRenderer { Shape { "forward", { slot("lighting") } }, clearRegistry, GraphPolicy {}, device(), *_scheduler, source };
		auto target = engine::graphics::RenderTarget {
			device(),
			make_smr<GraphFrameDriver>(device(), renderer, features, Settings {}, InputsFn {}, [](engine::render::RenderTargetKey) {})
		};

		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
		const auto makeChain = [&] {
			auto chain = make_smr<FakeSwapchain>(device());
			chain->consumes = true;
			auto pool = engine::graphics::CommandPool { device()->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			for (const auto idx : { 0uLL, 1uLL }) {
				const auto rest = vk::ImageMemoryBarrier2 {
					vk::PipelineStageFlagBits2::eNone, vk::AccessFlagBits2::eNone, vk::PipelineStageFlagBits2::eAllCommands,
					vk::AccessFlagBits2::eShaderRead, vk::ImageLayout::eUndefined, vk::ImageLayout::eShaderReadOnlyOptimal,
					vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, chain->at(idx)->buffer().image(), range
				};
				cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &rest });
			}

			cmd.end();
			cmd.submitWait();
			device()->graphicsQueue()->vkQueue().waitIdle();
			cmd.release();
			pool.destroy();
			return chain;
		};

		const auto driveOnce = [&] {
			auto done = std::atomic<u32> { 0uL };
			bool rendered = false;
			onFiber(
				[&] {
					rendered = target.drive(target.nextFrame());
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return rendered;
		};

		// a drive returns false while the graph of its key still compiles; bounded by attempts like pump(), not by a clock
		const auto driveRendered = [&] {
			for (auto attempt = 0uz; attempt < 100'000uz; ++attempt) {
				if (driveOnce()) {
					return true;
				}
			}

			return false;
		};

		ASSERT_TRUE(target.transitionToTarget(makeChain()).has_value());
		ASSERT_TRUE(driveRendered());
		EXPECT_TRUE(driveRendered());

		const auto retire = device()->graphicsQueue()->retire();
		const auto deferredBefore = retire->deferred();
		const auto ranBefore = retire->ran();

		// the recreate happens with frames of the old chain still in flight; its views must outlive them
		ASSERT_TRUE(target.transitionToTarget(makeChain()).has_value());

		for (auto i = 0; i < 4; ++i) {
			EXPECT_TRUE(driveRendered());
		}

		device()->vkDevice().waitIdle();
		// the dropped views leave through the retire queue, as the render tick drains it
		device()->graphicsQueue()->extract();
		EXPECT_GT(retire->deferred(), deferredBefore);
		EXPECT_EQ(retire->ran() - ranBefore, retire->deferred() - deferredBefore);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(GraphRendererGpu, DriveReturnsFalseWithoutImage) {
		auto driver = make_smr<RecordingDriver>();
		const auto* raw = driver.get();
		engine::graphics::RenderTarget target { device(), std::move(driver) };
		auto swapchain = make_smr<FakeSwapchain>(device());
		auto* chain = swapchain.get();
		chain->acquirable = false;
		ASSERT_TRUE(target.transitionToTarget(std::move(swapchain)).has_value());

		std::atomic<u32> done { 0uL };
		bool first = true;
		bool retried = true;
		onFiber(
			[&] {
				first = target.drive(0uLL);
				retried = target.drive(1uLL);
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		EXPECT_FALSE(first);
		EXPECT_FALSE(retried);
		EXPECT_EQ(raw->calls.load(), 0uL);
		EXPECT_EQ(chain->presents, 0uL);
	}

	TEST_F(GraphRendererGpu, TwoRenderersShareQueueTimeline) {
		GraphRenderer a { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		GraphRenderer b { Shape { "forward", { slot("lighting") } }, registry, GraphPolicy {}, device(), *_scheduler, source };
		EXPECT_EQ(a.timeline(), b.timeline());

		std::vector<FrameResult> framesA {};
		std::vector<FrameResult> framesB {};
		ASSERT_TRUE(pump(a, 64uL, Settings {}, framesA, [](const auto& r_) { return r_.rendered; }));
		ASSERT_TRUE(pump(b, 64uL, Settings {}, framesB, [](const auto& r_) { return r_.rendered; }));

		std::vector<u64> values { framesA.back().value, framesB.back().value };
		const FrameSync sync {};
		for (auto i = 0uz; i < 4uz; ++i) {
			const auto result = once(i % 2uz == 0uz ? a : b, sync, framesA.size() + framesB.size() + i);
			ASSERT_TRUE(result.rendered);
			values.push_back(result.value);
		}

		for (auto i = 1uz; i < values.size(); ++i) {
			EXPECT_GT(values[i], values[i - 1uz]);
		}
	}
}
