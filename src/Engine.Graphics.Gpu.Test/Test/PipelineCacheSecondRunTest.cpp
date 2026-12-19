#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"

import Engine.Accel.Command;
import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Core;
import Engine.Driver.Vulkan;
import Engine.Diagnostics;
import Engine.Graphics;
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
		struct RunResult {
			bool rendered = false;
			CacheCounters cache {};
			GraphCounters graph {};
			std::vector<u32> lut {};
			size_t loadedBlobBytes = 0uz;
			size_t savedBlobBytes = 0uz;
		};
	}

	/** The cold scene is only the IBL block (the BRDF LUT pass); not a full scene. */
	class PipelineCacheSecondRun :
		public ExecutorGpu {
	protected:
		std::filesystem::path dir {};

	protected:
		void SetUp() override {
			ExecutorGpu::SetUp();
			// shortcut: tick count instead of a process id keeps `windows.h` out of the test; unique enough per run
			const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
			dir = std::filesystem::temp_directory_path() / std::format(
				"hg-pipeline-cache-{}-{}", std::chrono::steady_clock::now().time_since_epoch().count(), info->name()
			);
		}

		void TearDown() override {
			std::error_code ignored {};
			std::filesystem::remove_all(dir, ignored);
			ExecutorGpu::TearDown();
		}

		/** Loads `dir`, renders the LUT until no pass is skipped, saves, and tears everything down again. */
		RunResult runOnce() {
			RunResult run {};
			const FeatureSet features { feature("sceneView") };
			VkPipelineBackend backend {};
			ArtifactStore artifacts {};
			PipelineCacheFiles files { dir };
			const auto driverFile = backend.driverFileName();
			{
				Vector<u8> blob {};
				files.load(artifacts, blob, driverFile);
				run.loadedBlobBytes = blob.size();
				if (not blob.empty()) {
					backend.seed(std::move(blob));
				}
			}

			{
				HostBuffer readback { device(), static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
				const ShaderReader reader { readShader };
				const auto effect = makeBrdfLutEffect(reader);
				if (effect == nullptr) {
					ADD_FAILURE() << "the BRDF LUT effect did not build";
					backend.release();
					return run;
				}

				BlockRegistry registry {};
				EXPECT_TRUE(registry.add(make_uptr<LutReadbackBlock>(effect, [] {})).has_value());

				PipelineCache cache { *_scheduler, backend, artifacts };
				CachedPipelineSource source { cache };
				{
					GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, source, &source };
					ImportMap imports {};
					imports.emplace(
						"lutReadback",
						ImportedResource {
							DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback.buffer.buffer }, .size = static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL }, 1uLL
						}
					);

					const auto deadline = std::chrono::steady_clock::now() + testDeadline;
					u64 frame = 0uLL;
					while (not run.rendered && std::chrono::steady_clock::now() < deadline && cache.counters().failures == 0uLL) {
						std::atomic<u32> done { 0uL };
						FrameResult result {};
						onFiber(
							[&] {
								result = renderer.frame(
									FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame, SwitchState {}, imports
								);
								++done;
							}
						);
						if (not eventually(done, 1uL)) {
							break;
						}

						++frame;
						run.rendered = result.rendered && result.skipped == 0uL;
						if (not run.rendered) {
							std::this_thread::yield();
						}
					}

					device()->vkDevice().waitIdle();
					run.graph = renderer.counters();
				}

				const auto words = readback.words();
				run.lut.assign(words.begin(), words.end());
				run.cache = cache.counters();
				const auto blob = backend.driverBlob();
				run.savedBlobBytes = blob.size();
				files.save(artifacts, blob, driverFile);
			}

			backend.release();
			return run;
		}
	};

	TEST_F(PipelineCacheSecondRun, IblBlockPipelinesComeFromDisk) {
		const auto first = runOnce();
		ASSERT_TRUE(first.rendered);
		// an all-zero LUT would make the run-2 comparison vacuous
		ASSERT_TRUE(std::ranges::any_of(first.lut, [](const u32 word_) { return word_ != 0uL; }));
		EXPECT_GT(first.cache.misses, 0uLL);
		EXPECT_GT(first.cache.driverCreates, 0uLL);
		EXPECT_EQ(first.cache.hitsT1a, 0uLL);
		EXPECT_GT(first.cache.driverCreateMicrosMax, 0uLL);
		EXPECT_GT(first.cache.fullCompiles, 0uLL);
		EXPECT_EQ(first.loadedBlobBytes, 0uz);

		const auto second = runOnce();
		ASSERT_TRUE(second.rendered);
		EXPECT_EQ(second.cache.hitsT1a, first.cache.misses);
		EXPECT_EQ(second.cache.fullCompiles, 0uLL);
		EXPECT_EQ(second.cache.failures, 0uLL);
		ASSERT_TRUE(std::ranges::any_of(second.lut, [](const u32 word_) { return word_ != 0uL; }));
		EXPECT_EQ(second.lut, first.lut);
		EXPECT_GT(second.loadedBlobBytes, 0uz);
		// the composer's PipelineLayoutCache no longer exists after Task 9 option C, so there is nothing to check for emptiness
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(PipelineCacheSecondRun, HitchCountersAreReadable) {
		const auto first = runOnce();
		ASSERT_TRUE(first.rendered);
		// no timing assertion in Debug; a hitch frame always adds more than 0 us
		EXPECT_EQ(first.graph.hitchFrames == 0uLL, first.graph.hitchMicros == 0uLL);
		std::println("framesWithSkip {} hitchFrames {} hitchMicros {}", first.graph.framesWithSkip, first.graph.hitchFrames, first.graph.hitchMicros);
	}
}
