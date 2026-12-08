#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ComputeEffect.hpp"
#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"

import Engine.Accel.Command;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		constexpr u32 count = 1000uL;
		constexpr u32 sentinel = 0xDEADBEEFuL;

		/** One compute pass: `dst[i] = src[i] * 3 + i` over the imported `src` and `dst`. */
		class ComputeSmokeBlock final :
			public EffectBlock {
		public:
			explicit ComputeSmokeBlock(EffectRef effect_) :
				effect(std::move(effect_)) {}

		public:
			EffectRef effect;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "compute-smoke";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto size = [](const u64 bytes_) {
					return SizeRule {
						.mode = SizeRule::Mode::eFixed, .bytes = bytes_, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
					};
				};
				const auto srcBytes = static_cast<u64>(count) * 4uLL;
				const auto dstBytes = static_cast<u64>(count + 1uL) * 4uLL;
				const auto src = builder_.import("src", BufferDesc { .size = size(srcBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead });
				const auto dst = builder_.import("dst", BufferDesc { .size = size(dstBytes) }, RestingState { vk::ImageLayout::eUndefined, Access::eStorageWrite });
				builder_.pass(
					          "smoke", [src, dst] {
						          return makeBody<LambdaBody>(
							          [=](ref<PassContext> c_) {
								          const auto pipeline = c_.pipeline();
								          if (pipeline == nullptr) {
									          return;
								          }

								          auto& cmd = c_.commands();
								          const auto n = count;
								          cmd.bindPipeline(pipeline);
								          cmd.bindBuffer(StringView { "src" }, src, 0uLL, srcBytes);
								          cmd.bindBuffer(StringView { "dst" }, dst, 0uLL, dstBytes);
								          cmd.pushConstants(0u, std::as_bytes(std::span { &n, 1uz }));
								          cmd.dispatch((n + 63uL) / 64uL, 1uL, 1uL);
							          }
						          );
					          }
				          )
				        .effect(effect)
				        .kind(PassKind::eCompute)
				        .reads(src, Access::eStorageRead)
				        .writes(dst, Access::eStorageWrite);
				builder_.slot(slot("lighting")).contributes(dst);
			}
		};
	}

	class ComputeKindGpu :
		public ExecutorGpu {
	protected:
		BlockRegistry registry {};
		VkPipelineBackend backend {};
		ArtifactStore artifacts {};
		uptr<PipelineCache> cache {};
		uptr<CachedPipelineSource> source {};
		const FeatureSet features { feature("sceneView") };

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

		bool pump(ref<GraphRenderer> renderer_, const u64 frame_, const ImportMap& imports_) {
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			while (std::chrono::steady_clock::now() < deadline) {
				std::atomic<u32> done { 0uL };
				FrameResult result {};
				onFiber(
					[&] {
						result = renderer_.frame(
							FrameTarget { .key = 1uLL, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame_, SwitchState {}, imports_
						);
						++done;
					}
				);
				if (not eventually(done, 1uL)) {
					return false;
				}

				if (result.rendered && result.skipped == 0uL) {
					return true;
				}

				if (cache->counters().failures > 0uLL) {
					return false;
				}

				std::this_thread::yield();
			}

			return false;
		}
	};

	TEST_F(ComputeKindGpu, SmokeMatchesCpu) {
		const auto effect = makeComputeEffect("smoke", smokeComputeSource);
		ASSERT_NE(effect, nullptr);
		ASSERT_TRUE(registry.add(make_uptr<ComputeSmokeBlock>(effect)).has_value());

		constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		HostBuffer src { device(), static_cast<u64>(count) * 4uLL, usage };
		HostBuffer dst { device(), static_cast<u64>(count + 1uL) * 4uLL, usage };
		for (u32 i = 0; i < count; ++i) {
			src.words()[i] = i * 7uL + 1uL;
		}

		ImportMap imports {};
		imports.emplace("src", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { src.buffer.buffer }, .size = static_cast<u64>(count) * 4uLL }, 1uLL });
		imports.emplace("dst", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { dst.buffer.buffer }, .size = static_cast<u64>(count + 1uL) * 4uLL }, 1uLL });

		GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto check = [&] {
			device()->vkDevice().waitIdle();
			const auto out = dst.words();
			for (u32 i = 0; i < count; ++i) {
				ASSERT_EQ(out[i], (i * 7uL + 1uL) * 3uL + i) << "element " << i;
			}

			ASSERT_EQ(out[count], sentinel);
		};

		std::ranges::fill(dst.words(), sentinel);
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		check();
		const auto compiles = cache->counters().fullCompiles;
		const auto creates = cache->counters().driverCreates;
		EXPECT_GE(creates, 1uL);

		std::ranges::fill(dst.words(), sentinel);
		ASSERT_TRUE(pump(renderer, 1uLL, imports));
		check();
		EXPECT_EQ(cache->counters().fullCompiles, compiles);
		EXPECT_EQ(cache->counters().driverCreates, creates);
		EXPECT_TRUE(validation().messages().empty());
	}
}
