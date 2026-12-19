#include "../pch.h"

/**/

#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"

import Engine.Accel.Command;
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		[[nodiscard]] Opt<String> readShader(const StringView include_) {
			const auto base = std::filesystem::path { HG_TEST_SHADER_ROOT }.lexically_normal();
			const auto nameText = fromByteString(include_);
			const auto namePath = nameText.has_value() ? pathFromUtf8(*nameText) : None;
			if (not namePath.has_value()) {
				return None;
			}

			const auto& name = *namePath;
			const auto candidate = (base / name).lexically_normal();
			const auto relative = candidate.lexically_relative(base);
			if (name.is_absolute() || relative.empty() || *relative.begin() == "..") {
				return None;
			}

			std::ifstream in { candidate, std::ios::binary };
			if (not in) {
				return None;
			}

			std::stringstream text;
			text << in.rdbuf();
			return SomeVal<String>(text.str());
		}

		std::atomic<u32> wantMask { 0uL };
		std::atomic<bool> drawn { false };
		std::atomic<const void*> lastPipeline { nullptr };

		/** Asks for the pipeline of the current mask at record time and draws once it is there. */
		class MaskBody final :
			public PassBody {
		public:
			explicit MaskBody(const ResourceHandle target_) :
				target(target_) {}

		public:
			ResourceHandle target;

		public:
			void record(ref<PassContext> context_) override {
				const auto mask = wantMask.load();
				const auto pipeline = context_.pipelineFor(mask);
				if (pipeline == nullptr) {
					return;
				}

				const auto colors = std::array {
					render::cmd::RenderingAttachment { whole(target), vk::ImageLayout::eColorAttachmentOptimal, vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eStore, {} }
				};
				context_.beginRendering(render::cmd::RenderingInfo {
					.colors = colors,
					.area = vk::Rect2D { { 0L, 0L }, { 64uL, 64uL } },
					.viewMask = mask
				});
				auto& cb = context_.commands();
				cb.bindPipeline(pipeline);
				cb.drawDispatch(1uL, 0uL, 6uL, 0uL);
				cb.endRendering();
				lastPipeline = pipeline.get();
				drawn = true;
			}
		};

		/** One effect pass over a 4-layer target whose view mask is only known at record time. */
		class RecordTimeBlock final :
			public EffectBlock {
		public:
			explicit RecordTimeBlock(EffectRef effect_) :
				effect(std::move(effect_)) {}

		public:
			EffectRef effect;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "record-time";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto color = builder_.resource(
					"viewColor",
					ImageDesc {
						.format = vk::Format::eR16G16Sfloat,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 64, 64, 1 }, .scale = 1.F },
						.layers = 4,
						.mips = 1,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None
					},
					Lifetime::ePersistent,
					Unwritten::eClear,
					RestingState { vk::ImageLayout::eColorAttachmentOptimal, Access::eColorWrite }
				);
				builder_.pass("views", [color] { return makeBody<MaskBody>(color); })
				        .effect(effect)
				        .views(ViewRange { 4u })
				        .writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};
	}

	class CachedPipelineSourceGpu :
		public ExecutorGpu {
	protected:
		VkPipelineBackend backend {};
		ArtifactStore artifacts {};
		uptr<PipelineCache> cache {};
		uptr<CachedPipelineSource> source {};

	protected:
		void SetUp() override {
			ExecutorGpu::SetUp();
			cache = make_uptr<PipelineCache>(*_scheduler, backend, artifacts);
			source = make_uptr<CachedPipelineSource>(*cache);
		}

		void TearDown() override {
			source.reset();
			cache.reset();
			backend.release();
			ExecutorGpu::TearDown();
		}

	protected:
		/** Renders frames until the body has drawn; the pipeline arrives asynchronously, so early frames record nothing. */
		bool drawUntil(ref<GraphRenderer> renderer_, ref<u64> frame_) {
			const FeatureSet features { feature("sceneView") };
			drawn = false;
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			while (std::chrono::steady_clock::now() < deadline) {
				std::atomic<u32> done { 0uL };
				const auto frame = frame_++;
				onFiber(
					[&] {
						std::ignore = renderer_.frame(
							FrameTarget { .key = targetKey, .extent = TargetExtent { .extent = math::uivec3 { 64, 64, 1 } }, .slot = 0uL }, features, Settings {}, frame,
							SwitchState {}, ImportMap {}
						);
						++done;
					}
				);
				if (not eventually(done, 1uL)) {
					return false;
				}

				if (drawn) {
					return true;
				}

				std::this_thread::yield();
			}

			return false;
		}
	};

	TEST_F(CachedPipelineSourceGpu, RecordTimeMasksGetTwoPipelines) {
		const ShaderReader reader { readShader };
		const auto effect = makeBrdfLutEffect(reader);
		ASSERT_NE(effect, nullptr);

		BlockRegistry registry {};
		ASSERT_TRUE(registry.add(make_uptr<RecordTimeBlock>(effect)).has_value());
		GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };

		u64 frame = 0uLL;
		wantMask = 0x3uL;
		ASSERT_TRUE(drawUntil(renderer, frame));
		const auto first = lastPipeline.load();
		const auto createdAfterFirst = cache->counters().driverCreates;

		wantMask = 0xFuL;
		ASSERT_TRUE(drawUntil(renderer, frame));
		const auto second = lastPipeline.load();
		device()->vkDevice().waitIdle();

		EXPECT_NE(first, nullptr);
		EXPECT_NE(second, nullptr);
		EXPECT_NE(first, second);
		EXPECT_EQ(cache->counters().driverCreates, createdAfterFirst + 1uL);
		EXPECT_EQ(cache->counters().driverCreates, 2uL);

		String joined {};
		for (const auto& m : validation().messages()) { joined.append(m).append(" | "); }

		EXPECT_TRUE(validation().messages().empty()) << joined;
	}
}
