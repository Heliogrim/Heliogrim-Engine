#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/SceneGpu.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

/*
 * Task 16 measurements; run on RelWithDebInfo with `--gtest_also_run_disabled_tests --gtest_filter=GraphBench.*`.
 * Each test prints `[bench]` lines; nothing here asserts a performance bound.
 */
namespace hg::test::gpu {
	namespace {
		using clock = std::chrono::steady_clock;

		struct Stats {
			double median = 0.;
			double p95 = 0.;
		};

		[[nodiscard]] Stats statsOf(Vector<double> samples_) {
			if (samples_.empty()) {
				return {};
			}

			std::ranges::sort(samples_);
			const auto at = [&](const double q_) {
				return samples_[std::min(samples_.size() - 1uz, static_cast<size_t>(q_ * static_cast<double>(samples_.size())))];
			};
			return { at(.5), at(.95) };
		}

		[[nodiscard]] double microsSince(const clock::time_point begin_) {
			return std::chrono::duration<double, std::micro>(clock::now() - begin_).count();
		}

		void printDevice(ref<const sptr<graphics::Device>> device_) {
			const auto chain = device_->vkPhysicalDevice().getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceDriverProperties>();
			const auto& props = chain.get<vk::PhysicalDeviceProperties2>().properties;
			const auto& driver = chain.get<vk::PhysicalDeviceDriverProperties>();
			std::println("[bench] device {} driver {} {}", props.deviceName.data(), driver.driverName.data(), driver.driverInfo.data());
		}
	}

	class GraphBench :
		public SceneGpu {
	protected:
		[[nodiscard]] bool validated() const noexcept override {
			return false;
		}
	};

	TEST_F(GraphBench, DISABLED_AliasingPeakAgainstDedicated) {
		printDevice(device());
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F } };
		mustAdd(scene.registry, make_uptr<EndBlock>(sceneColorFormat));
		features = scene.features;
		features.push_back(feature("present"));

		const auto shape = makeSceneShape();
		Arci<const CompiledGraph> compiled {};
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				auto result = GraphCompiler {}.compile(shape, scene.registry, features, Settings {}, *source);
				if (result.has_value()) {
					compiled = std::move(*result);
				}

				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		ASSERT_NE(compiled, nullptr);

		DeviceSizeQuery sizes { device(), [](StringView) { return 0uLL; } };
		for (const auto side : { std::pair { 1920uL, 1080uL }, std::pair { 64uL, 64uL } }) {
			const TargetExtent extent { .extent = math::uivec3 { side.first, side.second, 1uL } };
			const auto plan = planAliases(compiled->graph(), compiled->lifetimes(), sizes, extent);

			u64 peak = 0uLL;
			for (const auto& block : plan.blocks) {
				peak += block.size;
			}

			u64 dedicated = 0uLL;
			for (const auto& [handle, placement] : plan.placement) {
				dedicated += placement.size;
			}

			std::println(
				"[bench] alias {}x{} transients {} blocks {} peak {} B dedicated {} B saved {:.1f}%",
				side.first, side.second, plan.placement.size(), plan.blocks.size(), peak, dedicated,
				dedicated > 0uLL ? 100. * static_cast<double>(dedicated - peak) / static_cast<double>(dedicated) : 0.
			);
		}

		// the scene's transients all overlap, so a post-style chain with disjoint lifetimes shows what AliasPlan saves
		constexpr auto chainLength = 8uz;
		Declaration decl {};
		BlockBuilder builder { decl };
		const auto image = [&](const size_t i_) {
			return builder.resource(
				std::format("chain{}", i_),
				ImageDesc {
					.format = vk::Format::eR8G8B8A8Unorm,
					.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 1024uL, 1024uL, 1uL }, .scale = 1.F },
					.layers = 1uL,
					.mips = 1uL,
					.samples = vk::SampleCountFlagBits::e1,
					.clear = None
				},
				Lifetime::eTransient,
				Unwritten::eClear
			);
		};
		auto previous = image(0uz);
		builder.pass<NoBody>("chain0").kind(PassKind::eGraphics).writes(previous, Access::eColorWrite);
		for (auto i = 1uz; i < chainLength; ++i) {
			const auto next = image(i);
			builder.pass<NoBody>(std::format("chain{}", i)).kind(PassKind::eGraphics).reads(previous, Access::eSampled).writes(next, Access::eColorWrite);
			previous = next;
		}

		auto chain = compile(std::move(decl));
		ASSERT_NE(chain, nullptr);

		const auto plan = planAliases(chain->graph(), chain->lifetimes(), sizes, extentOf(64uL));
		u64 peak = 0uLL;
		for (const auto& block : plan.blocks) {
			peak += block.size;
		}

		u64 dedicated = 0uLL;
		for (const auto& [handle, placement] : plan.placement) {
			dedicated += placement.size;
		}

		std::println(
			"[bench] alias chain {}x 1024x1024 RGBA8 transients {} blocks {} peak {} B dedicated {} B saved {:.1f}%", chainLength,
			plan.placement.size(), plan.blocks.size(), peak, dedicated,
			dedicated > 0uLL ? 100. * static_cast<double>(dedicated - peak) / static_cast<double>(dedicated) : 0.
		);

	}

	TEST_F(GraphBench, DISABLED_CompileCacheHitAgainstForcedCompile) {
		constexpr auto keyRuns = 30uz;
		constexpr auto frameRuns = 600uz;

		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F } };
		mustAdd(scene.registry, make_uptr<EndBlock>(sceneColorFormat));
		features = scene.features;
		features.push_back(feature("present"));

		const auto shape = makeSceneShape();
		Vector<double> keys {};
		for (auto run = 0uz; run < keyRuns; ++run) {
			const auto keyBegin = clock::now();
			[[maybe_unused]] const auto key = keyOf(shape, features, Settings { .hash = run });
			keys.push_back(microsSince(keyBegin));
		}

		GraphRenderer renderer { shape, scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		// renders until the compiled graph is active with every pipeline ready; later frames all hit the cache
		ASSERT_TRUE(pump(renderer, 0uLL, scene.imports)) << "never became ready";

		// same frame call both ways: an unchanged key hits the cache, a key changing every frame forces a compile
		const auto measure = [&](const bool changing_, const u64 first_) {
			Vector<double> frames {};
			for (auto frame = first_; frame < first_ + frameRuns; ++frame) {
				std::atomic<u32> done { 0uL };
				onFiber(
					[&] {
						const auto begin = clock::now();
						[[maybe_unused]] const auto result = renderer.frame(
							FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features,
							Settings { .hash = changing_ ? frame : 0uLL }, frame, SwitchState {}, scene.imports
						);
						frames.push_back(microsSince(begin));
						++done;
					}
				);
				EXPECT_TRUE(eventually(done, 1uL));
			}

			return frames;
		};

		const auto unchanged = measure(false, 1uLL);
		EXPECT_EQ(renderer.counters().compiles, 1uLL);
		const auto changing = measure(true, 1uLL + frameRuns);
		const auto compiles = renderer.counters().compiles - 1uLL;

		device()->vkDevice().waitIdle();

		const auto key = statsOf(keys);
		const auto hit = statsOf(unchanged);
		const auto miss = statsOf(changing);
		std::println("[bench] compile keyOf median {:.2f} us p95 {:.2f} us", key.median, key.p95);
		std::println("[bench] frame unchanged-key median {:.1f} us p95 {:.1f} us ({} frames, 64x64)", hit.median, hit.p95, frameRuns);
		std::println(
			"[bench] frame changing-key median {:.1f} us p95 {:.1f} us ({} frames, {} compiles started)", miss.median, miss.p95, frameRuns,
			compiles
		);
	}

	TEST_F(GraphBench, DISABLED_RecordingTraceAcrossFibers) {
		constexpr auto passCount = 16uz;
		// stands in for the recording work of a real pass, so the overlap across workers is visible
		constexpr auto bodyWork = std::chrono::microseconds { 200 };

		Declaration decl {};
		BlockBuilder builder { decl };
		for (auto i = 0uz; i < passCount; ++i) {
			const auto buffer = builder.resource(
				std::format("buffer{}", i),
				BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL } },
				Lifetime::eTransient,
				Unwritten::eClear
			);
			builder.pass<NoBody>(std::format("fill{}", i)).kind(PassKind::eTransfer).writes(buffer, Access::eTransferDst);
		}

		auto compiled = compile(std::move(decl));
		ASSERT_EQ(compiled->passes().size(), passCount);

		DeviceBlockSource blocks { device() };
		ResourcePool pool { blocks };
		FrameState state { device(), pool, compiled, [](StringView) { return 0uLL; }, extentOf(64uL) };
		state.activate();

		struct Span {
			u64 worker;
			double begin;
			double end;
		};

		concurrent::SpinMutex guard {};
		Vector<Span> spans {};
		const auto origin = clock::now();
		LambdaBody body {
			[&](ref<PassContext>) {
				const auto begin = clock::now();
				while (clock::now() - begin < bodyWork) {}

				const auto end = clock::now();
				concurrent::SpinLock lock { guard };
				spans.push_back(
					Span {
						engine::scheduler::thread::self::getIdx(),
						std::chrono::duration<double, std::micro>(begin - origin).count(),
						std::chrono::duration<double, std::micro>(end - origin).count()
					}
				);
			}
		};
		std::array<ptr<PassBody>, passCount> bodies {};
		bodies.fill(&body);

		CommandPools pools { device() };
		Executor executor { device(), *_scheduler, pools, nullptr, make_uptr<driver::vk::VkRCmdTranslator>() };
		driver::vk::VkTimeline timeline { device()->vkDevice() };

		double wall = 0.;
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				const auto begin = clock::now();
				const auto value = executor.execute(*compiled, state, 0uL, {}, bodies, timeline, 0uLL);
				wall = microsSince(begin);
				timeline.waitable(value)->wait();
				++done;
			}
		);
		const bool finished = eventually(done, 1uL);
		timeline.shutdown();
		device()->graphicsQueue()->vkQueue().waitIdle();
		ASSERT_TRUE(finished);

		std::ranges::sort(spans, {}, &Span::begin);
		DenseSet<u64> workers {};
		for (const auto& span : spans) {
			workers.insert(span.worker);
			std::println("[bench] trace worker {} begin {:.1f} us end {:.1f} us", span.worker, span.begin, span.end);
		}

		std::println(
			"[bench] trace passes {} workers {} execute {:.1f} us serial body sum {:.1f} us",
			spans.size(), workers.size(), wall, static_cast<double>(passCount * bodyWork.count())
		);
		executor.retire(0uL, timeline);
	}

	namespace {
		constexpr auto benchColor = vk::Format::eR16G16B16A16Sfloat;
		constexpr auto benchDepth = vk::Format::eD32Sfloat;
		constexpr vk::Extent2D benchExtent { 1920u, 1080u };
		/* overdraw of the "material" pass: fullscreen triangles at one depth, all passing LessOrEqual */
		constexpr u32 materialLayers = 8u;

		/* glslc -O --target-env=vulkan1.3: gl_Position = vec4(((i << 1) & 2) * 2 - 1, (i & 2) * 2 - 1, 0.5, 1) of gl_VertexIndex i */
		constexpr u32 fullscreenVs[] {
			0x07230203, 0x00010600, 0x000d000b, 0x00000025, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
			0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
			0x0007000f, 0x00000000, 0x00000004, 0x6e69616d, 0x00000000, 0x0000000d, 0x00000011, 0x00030047,
			0x0000000b, 0x00000002, 0x00050048, 0x0000000b, 0x00000000, 0x0000000b, 0x00000000, 0x00050048,
			0x0000000b, 0x00000001, 0x0000000b, 0x00000001, 0x00050048, 0x0000000b, 0x00000002, 0x0000000b,
			0x00000003, 0x00050048, 0x0000000b, 0x00000003, 0x0000000b, 0x00000004, 0x00040047, 0x00000011,
			0x0000000b, 0x0000002a, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00030016,
			0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006, 0x00000004, 0x00040015, 0x00000008,
			0x00000020, 0x00000000, 0x0004002b, 0x00000008, 0x00000009, 0x00000001, 0x0004001c, 0x0000000a,
			0x00000006, 0x00000009, 0x0006001e, 0x0000000b, 0x00000007, 0x00000006, 0x0000000a, 0x0000000a,
			0x00040020, 0x0000000c, 0x00000003, 0x0000000b, 0x0004003b, 0x0000000c, 0x0000000d, 0x00000003,
			0x00040015, 0x0000000e, 0x00000020, 0x00000001, 0x0004002b, 0x0000000e, 0x0000000f, 0x00000000,
			0x00040020, 0x00000010, 0x00000001, 0x0000000e, 0x0004003b, 0x00000010, 0x00000011, 0x00000001,
			0x0004002b, 0x0000000e, 0x00000013, 0x00000001, 0x0004002b, 0x0000000e, 0x00000015, 0x00000002,
			0x0004002b, 0x00000006, 0x00000018, 0x40000000, 0x0004002b, 0x00000006, 0x0000001a, 0x3f800000,
			0x0004002b, 0x00000006, 0x00000021, 0x3f000000, 0x00040020, 0x00000023, 0x00000003, 0x00000007,
			0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0004003d,
			0x0000000e, 0x00000012, 0x00000011, 0x000500c4, 0x0000000e, 0x00000014, 0x00000012, 0x00000013,
			0x000500c7, 0x0000000e, 0x00000016, 0x00000014, 0x00000015, 0x0004006f, 0x00000006, 0x00000017,
			0x00000016, 0x00050085, 0x00000006, 0x00000019, 0x00000017, 0x00000018, 0x00050083, 0x00000006,
			0x0000001b, 0x00000019, 0x0000001a, 0x000500c7, 0x0000000e, 0x0000001d, 0x00000012, 0x00000015,
			0x0004006f, 0x00000006, 0x0000001e, 0x0000001d, 0x00050085, 0x00000006, 0x0000001f, 0x0000001e,
			0x00000018, 0x00050083, 0x00000006, 0x00000020, 0x0000001f, 0x0000001a, 0x00070050, 0x00000007,
			0x00000022, 0x0000001b, 0x00000020, 0x00000021, 0x0000001a, 0x00050041, 0x00000023, 0x00000024,
			0x0000000d, 0x0000000f, 0x0003003e, 0x00000024, 0x00000022, 0x000100fd, 0x00010038,
		};

		/* glslc -O --target-env=vulkan1.3: location 0 = vec4(0.25, 0.25, 1, 1) */
		constexpr u32 constantFs[] {
			0x07230203, 0x00010600, 0x000d000b, 0x0000000d, 0x00000000, 0x00020011, 0x00000001, 0x0006000b,
			0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e, 0x00000000, 0x0003000e, 0x00000000, 0x00000001,
			0x0006000f, 0x00000004, 0x00000004, 0x6e69616d, 0x00000000, 0x00000009, 0x00030010, 0x00000004,
			0x00000007, 0x00040047, 0x00000009, 0x0000001e, 0x00000000, 0x00020013, 0x00000002, 0x00030021,
			0x00000003, 0x00000002, 0x00030016, 0x00000006, 0x00000020, 0x00040017, 0x00000007, 0x00000006,
			0x00000004, 0x00040020, 0x00000008, 0x00000003, 0x00000007, 0x0004003b, 0x00000008, 0x00000009,
			0x00000003, 0x0004002b, 0x00000006, 0x0000000a, 0x3e800000, 0x0004002b, 0x00000006, 0x0000000b,
			0x3f800000, 0x0007002c, 0x00000007, 0x0000000c, 0x0000000a, 0x0000000a, 0x0000000b, 0x0000000b,
			0x00050036, 0x00000002, 0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x0003003e,
			0x00000009, 0x0000000c, 0x000100fd, 0x00010038,
		};

		[[nodiscard]] vk::ShaderModule moduleOf(const vk::Device device_, const std::span<const u32> words_) {
			return device_.createShaderModule(vk::ShaderModuleCreateInfo { {}, words_.size_bytes(), words_.data() });
		}

		struct BenchImage {
			vk::Image image;
			vk::DeviceMemory memory;
			vk::ImageView view;
		};

		[[nodiscard]] BenchImage makeImage(ref<const sptr<graphics::Device>> device_, const vk::Format format_, const bool depth_) {
			const auto vkDev = device_->vkDevice();
			BenchImage out {};
			out.image = vkDev.createImage(
				vk::ImageCreateInfo {
					{}, vk::ImageType::e2D, format_, vk::Extent3D { benchExtent, 1u }, 1u, 1u, vk::SampleCountFlagBits::e1, vk::ImageTiling::eOptimal,
					depth_ ? vk::ImageUsageFlagBits::eDepthStencilAttachment : vk::ImageUsageFlagBits::eColorAttachment
				}
			);

			const auto req = vkDev.getImageMemoryRequirements(out.image);
			const auto props = device_->vkPhysicalDevice().getMemoryProperties();
			u32 type = 0u;
			while (type < props.memoryTypeCount && not((req.memoryTypeBits & (1u << type)) && (props.memoryTypes[type].propertyFlags & vk::MemoryPropertyFlagBits::eDeviceLocal))) {
				++type;
			}

			if (type == props.memoryTypeCount) {
				throw std::runtime_error { "no device-local memory type for the bench image" };
			}

			out.memory = vkDev.allocateMemory(vk::MemoryAllocateInfo { req.size, type });
			vkDev.bindImageMemory(out.image, out.memory, 0uLL);
			out.view = vkDev.createImageView(
				vk::ImageViewCreateInfo {
					{}, out.image, vk::ImageViewType::e2D, format_, {},
					vk::ImageSubresourceRange { depth_ ? vk::ImageAspectFlagBits::eDepth : vk::ImageAspectFlagBits::eColor, 0u, 1u, 0u, 1u }
				}
			);
			return out;
		}

		void destroyImage(const vk::Device device_, ref<const BenchImage> image_) {
			device_.destroyImageView(image_.view);
			device_.destroyImage(image_.image);
			device_.freeMemory(image_.memory);
		}

		/**
		 * A depth-tested overdraw "material" pass into colour+depth, then a fullscreen "post" pass into a second colour
		 * target, recorded either with dynamic rendering or with render-pass and framebuffer objects (design 16.9).
		 */
		class RenderScopeBench {
		public:
			RenderScopeBench(ref<const sptr<graphics::Device>> device_, const bool dynamic_) :
				_device(device_),
				_dynamic(dynamic_) {
				const auto vkDev = _device->vkDevice();
				_scene = makeImage(_device, benchColor, false);
				_depth = makeImage(_device, benchDepth, true);
				_post = makeImage(_device, benchColor, false);

				_vs = moduleOf(vkDev, fullscreenVs);
				_fs = moduleOf(vkDev, constantFs);
				_layout = vkDev.createPipelineLayout(vk::PipelineLayoutCreateInfo {});

				if (not _dynamic) {
					makeRenderPasses();
				}

				_material = makePipeline(true);
				_postPipeline = makePipeline(false);

				_pool = vkDev.createCommandPool(vk::CommandPoolCreateInfo { {}, _device->graphicsQueue()->familyIdx() });
				_cmd = vkDev.allocateCommandBuffers(vk::CommandBufferAllocateInfo { _pool, vk::CommandBufferLevel::ePrimary, 1u }).front();
				_fence = vkDev.createFence(vk::FenceCreateInfo {});
				_queries = vkDev.createQueryPool(vk::QueryPoolCreateInfo { {}, vk::QueryType::eTimestamp, 2u });
				_period = _device->vkPhysicalDevice().getProperties().limits.timestampPeriod;

				// both variants keep the attachments in attachment layouts, so neither pays a layout transition per frame
				_cmd.begin(vk::CommandBufferBeginInfo { vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
				const std::array barriers {
					layoutBarrier(_scene.image, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageAspectFlagBits::eColor),
					layoutBarrier(_depth.image, vk::ImageLayout::eDepthAttachmentOptimal, vk::ImageAspectFlagBits::eDepth),
					layoutBarrier(_post.image, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageAspectFlagBits::eColor)
				};
				_cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTopOfPipe, vk::PipelineStageFlagBits::eAllCommands, {}, {}, {}, barriers);
				_cmd.end();
				submitAndWait();
			}

			RenderScopeBench(ref<const RenderScopeBench>) = delete;

			~RenderScopeBench() {
				const auto vkDev = _device->vkDevice();
				vkDev.waitIdle();
				vkDev.destroyQueryPool(_queries);
				vkDev.destroyFence(_fence);
				vkDev.destroyCommandPool(_pool);
				vkDev.destroyPipeline(_material);
				vkDev.destroyPipeline(_postPipeline);
				vkDev.destroyFramebuffer(_materialFramebuffer);
				vkDev.destroyFramebuffer(_postFramebuffer);
				vkDev.destroyRenderPass(_materialPass);
				vkDev.destroyRenderPass(_postPass);
				vkDev.destroyPipelineLayout(_layout);
				vkDev.destroyShaderModule(_vs);
				vkDev.destroyShaderModule(_fs);
				destroyImage(vkDev, _scene);
				destroyImage(vkDev, _depth);
				destroyImage(vkDev, _post);
			}

		private:
			sptr<graphics::Device> _device;
			bool _dynamic;

			BenchImage _scene;
			BenchImage _depth;
			BenchImage _post;

			vk::ShaderModule _vs;
			vk::ShaderModule _fs;
			vk::PipelineLayout _layout;
			vk::Pipeline _material;
			vk::Pipeline _postPipeline;

			/* render-pass variant only */
			vk::RenderPass _materialPass;
			vk::RenderPass _postPass;
			vk::Framebuffer _materialFramebuffer;
			vk::Framebuffer _postFramebuffer;

			vk::CommandPool _pool;
			vk::CommandBuffer _cmd;
			vk::Fence _fence;
			vk::QueryPool _queries;
			float _period = 1.F;

		private:
			[[nodiscard]] static vk::ImageMemoryBarrier layoutBarrier(const vk::Image image_, const vk::ImageLayout layout_, const vk::ImageAspectFlags aspect_) {
				return vk::ImageMemoryBarrier {
					{}, vk::AccessFlagBits::eMemoryWrite, vk::ImageLayout::eUndefined, layout_, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image_,
					vk::ImageSubresourceRange { aspect_, 0u, 1u, 0u, 1u }
				};
			}

			void makeRenderPasses() {
				const auto vkDev = _device->vkDevice();
				// mirrors the barrier the dynamic variant records before each pass
				const vk::SubpassDependency dependency {
					VK_SUBPASS_EXTERNAL, 0u,
					vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eLateFragmentTests,
					vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eEarlyFragmentTests,
					vk::AccessFlagBits::eColorAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentWrite,
					vk::AccessFlagBits::eColorAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentRead
				};

				const vk::AttachmentDescription color {
					{}, benchColor, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
					vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eColorAttachmentOptimal
				};
				const vk::AttachmentDescription depth {
					{}, benchDepth, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eDontCare,
					vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eDepthAttachmentOptimal, vk::ImageLayout::eDepthAttachmentOptimal
				};
				const vk::AttachmentReference colorRef { 0u, vk::ImageLayout::eColorAttachmentOptimal };
				const vk::AttachmentReference depthRef { 1u, vk::ImageLayout::eDepthAttachmentOptimal };

				const std::array materialAttachments { color, depth };
				const vk::SubpassDescription materialSubpass { {}, vk::PipelineBindPoint::eGraphics, {}, colorRef, {}, &depthRef };
				_materialPass = vkDev.createRenderPass(vk::RenderPassCreateInfo { {}, materialAttachments, materialSubpass, dependency });

				const vk::SubpassDescription postSubpass { {}, vk::PipelineBindPoint::eGraphics, {}, colorRef };
				_postPass = vkDev.createRenderPass(vk::RenderPassCreateInfo { {}, color, postSubpass, dependency });

				const std::array materialViews { _scene.view, _depth.view };
				_materialFramebuffer = vkDev.createFramebuffer(vk::FramebufferCreateInfo { {}, _materialPass, materialViews, benchExtent.width, benchExtent.height, 1u });
				_postFramebuffer = vkDev.createFramebuffer(vk::FramebufferCreateInfo { {}, _postPass, _post.view, benchExtent.width, benchExtent.height, 1u });
			}

			[[nodiscard]] vk::Pipeline makePipeline(const bool material_) const {
				const std::array stages {
					vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eVertex, _vs, "main" },
					vk::PipelineShaderStageCreateInfo { {}, vk::ShaderStageFlagBits::eFragment, _fs, "main" }
				};
				const vk::PipelineVertexInputStateCreateInfo vertexInput {};
				const vk::PipelineInputAssemblyStateCreateInfo assembly { {}, vk::PrimitiveTopology::eTriangleList };
				const vk::PipelineViewportStateCreateInfo viewport { {}, 1u, nullptr, 1u, nullptr };
				vk::PipelineRasterizationStateCreateInfo raster {};
				raster.lineWidth = 1.F;
				const vk::PipelineMultisampleStateCreateInfo multisample {};
				const vk::PipelineDepthStencilStateCreateInfo depth { {}, material_, material_, vk::CompareOp::eLessOrEqual };
				vk::PipelineColorBlendAttachmentState blendAttachment {};
				blendAttachment.colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
				const vk::PipelineColorBlendStateCreateInfo blend { {}, false, vk::LogicOp::eCopy, blendAttachment };
				const std::array dynamicStates { vk::DynamicState::eViewport, vk::DynamicState::eScissor };
				const vk::PipelineDynamicStateCreateInfo dynamicState { {}, dynamicStates };

				const vk::PipelineRenderingCreateInfo rendering { 0u, benchColor, material_ ? benchDepth : vk::Format::eUndefined };
				vk::GraphicsPipelineCreateInfo info {
					{}, stages, &vertexInput, &assembly, nullptr, &viewport, &raster, &multisample, material_ ? &depth : nullptr, &blend, &dynamicState, _layout
				};
				if (_dynamic) {
					info.pNext = &rendering;

				} else {
					info.renderPass = material_ ? _materialPass : _postPass;
				}

				return _device->vkDevice().createGraphicsPipeline(nullptr, info).value;
			}

			void submitAndWait() {
				{
					concurrent::SpinLock lock { _device->graphicsQueue()->submitMutex() };
					_device->graphicsQueue()->vkQueue().submit(vk::SubmitInfo { {}, {}, _cmd }, _fence);
				}

				[[maybe_unused]] const auto waited = _device->vkDevice().waitForFences(_fence, true, ~0uLL);
				_device->vkDevice().resetFences(_fence);
			}

			void scope(const bool material_) {
				const vk::Rect2D area { {}, benchExtent };
				const vk::ClearValue clearColor { vk::ClearColorValue { std::array { 0.F, 0.F, 0.F, 1.F } } };
				const vk::ClearValue clearDepth { vk::ClearDepthStencilValue { 1.F, 0u } };
				const auto& target = material_ ? _scene : _post;

				if (_dynamic) {
					const vk::MemoryBarrier barrier {
						vk::AccessFlagBits::eColorAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentWrite,
						vk::AccessFlagBits::eColorAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentRead
					};
					_cmd.pipelineBarrier(
						vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eLateFragmentTests,
						vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eEarlyFragmentTests, {}, barrier, {}, {}
					);

					const vk::RenderingAttachmentInfo color {
						target.view, vk::ImageLayout::eColorAttachmentOptimal, {}, {}, {}, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore, clearColor
					};
					const vk::RenderingAttachmentInfo depth {
						_depth.view, vk::ImageLayout::eDepthAttachmentOptimal, {}, {}, {}, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eDontCare, clearDepth
					};
					_cmd.beginRendering(vk::RenderingInfo { {}, area, 1u, 0u, color, material_ ? &depth : nullptr });

				} else {
					const std::array clears { clearColor, clearDepth };
					_cmd.beginRenderPass(
						vk::RenderPassBeginInfo {
							material_ ? _materialPass : _postPass, material_ ? _materialFramebuffer : _postFramebuffer, area,
							material_ ? 2u : 1u, clears.data()
						},
						vk::SubpassContents::eInline
					);
				}

				_cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, material_ ? _material : _postPipeline);
				_cmd.setViewport(0u, vk::Viewport { 0.F, 0.F, static_cast<float>(benchExtent.width), static_cast<float>(benchExtent.height), 0.F, 1.F });
				_cmd.setScissor(0u, area);
				_cmd.draw(3u, material_ ? materialLayers : 1u, 0u, 0u);

				if (_dynamic) {
					_cmd.endRendering();

				} else {
					_cmd.endRenderPass();
				}
			}

		public:
			/** One frame: returns {CPU record+submit us, GPU us}. */
			[[nodiscard]] std::pair<double, double> frame() {
				const auto vkDev = _device->vkDevice();
				const auto begin = clock::now();
				vkDev.resetCommandPool(_pool);
				_cmd.begin(vk::CommandBufferBeginInfo { vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
				_cmd.resetQueryPool(_queries, 0u, 2u);
				_cmd.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe, _queries, 0u);
				scope(true);
				scope(false);
				_cmd.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe, _queries, 1u);
				_cmd.end();
				{
					concurrent::SpinLock lock { _device->graphicsQueue()->submitMutex() };
					_device->graphicsQueue()->vkQueue().submit(vk::SubmitInfo { {}, {}, _cmd }, _fence);
				}

				const auto cpu = microsSince(begin);

				[[maybe_unused]] const auto waited = vkDev.waitForFences(_fence, true, ~0uLL);
				vkDev.resetFences(_fence);
				std::array<u64, 2> stamps {};
				[[maybe_unused]] const auto read = vkDev.getQueryPoolResults(
					_queries, 0u, 2u, sizeof(stamps), stamps.data(), sizeof(u64), vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWait
				);
				return { cpu, static_cast<double>(stamps[1] - stamps[0]) * _period / 1000. };
			}
		};
	}

	TEST_F(GraphBench, DISABLED_DynamicRenderingAgainstRenderPass) {
		constexpr auto runs = 3uz;
		constexpr auto frameCount = 600uz;
		constexpr auto warmup = 300uz;

		printDevice(device());
		// runs interleave the variants so drift (clocks, thermals) hits both alike; each round reports dynamic minus render pass
		for (auto run = 0uz; run < runs; ++run) {
			std::array<Stats, 2> cpuOf {};
			std::array<Stats, 2> gpuOf {};
			for (const auto dynamic : { true, false }) {
				RenderScopeBench bench { device(), dynamic };
				for (auto i = 0uz; i < warmup; ++i) {
					[[maybe_unused]] const auto ignored = bench.frame();
				}

				Vector<double> cpu {};
				Vector<double> gpu {};
				for (auto i = 0uz; i < frameCount; ++i) {
					const auto [c, g] = bench.frame();
					cpu.push_back(c);
					gpu.push_back(g);
				}

				const auto cpuStats = statsOf(cpu);
				const auto gpuStats = statsOf(gpu);
				std::println(
					"[bench] scope run {} {} cpu median {:.2f} us p95 {:.2f} us gpu median {:.2f} us p95 {:.2f} us",
					run, dynamic ? "dynamic" : "renderpass", cpuStats.median, cpuStats.p95, gpuStats.median, gpuStats.p95
				);
				cpuOf[dynamic ? 0uz : 1uz] = cpuStats;
				gpuOf[dynamic ? 0uz : 1uz] = gpuStats;
			}

			std::println(
				"[bench] scope run {} delta dynamic-renderpass cpu median {:+.2f} us gpu median {:+.2f} us ({:+.2f}%)", run,
				cpuOf[0].median - cpuOf[1].median, gpuOf[0].median - gpuOf[1].median,
				gpuOf[1].median > 0. ? 100. * (gpuOf[0].median - gpuOf[1].median) / gpuOf[1].median : 0.
			);
		}

	}
}
