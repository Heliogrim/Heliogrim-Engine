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
import Engine.Accel.Lang;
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
		/* CPU mirror of brdfLut.gen.fs.asl and shared/math.asl, f32 throughout. */
		using v3 = std::array<float, 3>;

		float dot(const v3& a, const v3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

		v3 norm(const v3& a) {
			const auto l = std::sqrt(dot(a, a));
			return { a[0] / l, a[1] / l, a[2] / l };
		}

		v3 cross(const v3& a, const v3& b) { return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] }; }

		float randomOf(const float x_, const float y_) {
			const auto dt = x_ * 12.9898F + y_ * 78.233F;
			const auto sn = dt - 3.14F * std::floor(dt / 3.14F);
			const auto s = std::sin(sn) * 43758.5453F;
			return s - std::floor(s);
		}

		std::pair<float, float> lutReference(const float ndvIn_, const float rough_) {
			const v3 n { 0.F, 0.F, 1.F };
			const v3 v { std::sqrt(1.F - ndvIn_ * ndvIn_), 0.F, ndvIn_ };
			const auto pi = 3.1415926535897932384626433832795F;
			float lx = 0.F, ly = 0.F;
			constexpr u32 count = 1024uL;
			for (u32 i = 0; i < count; ++i) {
				auto bits = (i << 16u) | (i >> 16u);
				bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
				bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
				bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
				bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
				const auto xx = static_cast<float>(i) / static_cast<float>(count);
				const auto xy = static_cast<float>(bits) * 2.3283064365386963e-10F;

				const auto a = rough_ * rough_;
				const auto phi = 2.F * pi * xx + randomOf(n[0], n[2]) * 0.1F;
				const auto ct = std::clamp(std::sqrt((1.F - xy) / (1.F + (a * a - 1.F) * xy)), 0.F, 1.F);
				const auto st = std::sqrt(std::clamp(1.F - ct * ct, 0.F, 1.F));
				const v3 hs { st * std::cos(phi), st * std::sin(phi), ct };
				const v3 up = std::abs(n[2]) < 0.999F ? v3 { 0.F, 0.F, 1.F } : v3 { 1.F, 0.F, 0.F };
				const auto tangent = norm(cross(up, n));
				const auto bitangent = norm(cross(n, tangent));
				v3 h {};
				for (auto k = 0; k < 3; ++k) { h[k] = tangent[k] * hs[0] + bitangent[k] * hs[1] + n[k] * hs[2]; }

				h = norm(h);

				const auto vh = dot(v, h);
				v3 l {};
				for (auto k = 0; k < 3; ++k) { l[k] = 2.F * vh * h[k] - v[k]; }

				const auto ndl = std::max(dot(n, l), 0.F);
				const auto ndv = std::max(dot(n, v), 0.F);
				const auto vdh = std::max(vh, 0.F);
				const auto ndh = std::max(dot(h, n), 0.F);
				if (ndl > 0.F) {
					// geoSchSmith is called as (ndl, ndv, rough) by the legacy shader
					const auto k = rough_ * rough_ / 2.F;
					const auto g = (ndl / (ndl * (1.F - k) + k)) * (ndv / (ndv * (1.F - k) + k));
					const auto gv = g * vdh / (ndh * ndv);
					const auto f = std::pow(1.F - vdh, 5.F);
					lx += (1.F - f) * gv;
					ly += f * gv;
				}
			}

			return { lx / count, ly / count };
		}

		float halfToFloat(const u16 h_) {
			const auto e = (h_ >> 10) & 0x1F;
			const auto m = static_cast<float>(h_ & 0x3FF);
			const auto s = (h_ & 0x8000) != 0 ? -1.F : 1.F;
			if (e == 0) { return s * std::ldexp(m, -24); }

			return s * std::ldexp(1.F + m / 1024.F, static_cast<int>(e) - 15);
		}

		std::atomic<u32> lutRuns { 0uL };

		class CubeCopyBody final :
			public PassBody {
		public:
			ResourceHandle cube;
			ResourceHandle out;

			u32 mip;
			u32 edge;

			CubeCopyBody(const ResourceHandle cube_, const ResourceHandle out_, const u32 mip_, const u32 edge_) :
				cube(cube_),
				out(out_),
				mip(mip_),
				edge(edge_) {}

			void record(ref<PassContext> context_) override {
				context_.commands().copy(
					ResourceView { cube, Range { mip, 1uL }, Range { 0uL, 6uL }, vk::ImageAspectFlagBits::eColor }, out, edge, edge, 1u
				);
			}
		};

		/** Declares the prefilter (f16) or irradiance (f32) cube like `BrdfIblBlock` and copies mips `0..mips` of all six faces into imported buffers `cubeReadback<mip>`. */
		class CubeReadbackBlock final :
			public EffectBlock {
		public:
			EffectRef effect;

			bool irradiance;
			u32 mips;

			CubeReadbackBlock(EffectRef effect_, const bool irradiance_, const u32 mips_) :
				effect(std::move(effect_)),
				irradiance(irradiance_),
				mips(mips_) {}

			[[nodiscard]] static u32 edgeOf(const bool irradiance_, const u32 mip_) {
				return (irradiance_ ? brdfIrradianceSize : brdfPrefilterSize) >> mip_;
			}

			[[nodiscard]] static u64 bytesOf(const bool irradiance_, const u32 mip_) {
				const auto edge = static_cast<u64>(edgeOf(irradiance_, mip_));
				return edge * edge * (irradiance_ ? 16uLL : 8uLL) * 6uLL;
			}

			[[nodiscard]] StringView name() const noexcept override {
				return "cube-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneView"));
				const auto resting = RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled };
				const auto cubeOf = [](const u32 size_, const u32 mips_, const vk::Format format_) {
					return ImageDesc {
						.format = format_,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { size_, size_, 1 }, .scale = 1.F },
						.layers = 6,
						.mips = mips_,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = true
					};
				};
				const auto sky = builder_.import("skyEnvironment", cubeOf(1, 1, vk::Format::eR16G16B16A16Sfloat), resting);
				const auto cube = irradiance ?
					builder_.resource("brdfIrradiance", cubeOf(brdfIrradianceSize, brdfIrradianceMips, vk::Format::eR32G32B32A32Sfloat), Lifetime::ePersistent, Unwritten::eClear, resting) :
					builder_.resource("brdfPrefilter", cubeOf(brdfPrefilterSize, brdfPrefilterMips, vk::Format::eR16G16B16A16Sfloat), Lifetime::ePersistent, Unwritten::eClear, resting);
				auto pass = irradiance ?
					builder_.pass("brdfIrradiance", [cube] { return makeBody<BrdfIrradiancePass>(cube, BrdfCubePass::OnRecord {}); }) :
					builder_.pass("brdfPrefilter", [cube] { return makeBody<BrdfPrefilterPass>(cube, BrdfCubePass::OnRecord {}); });
				pass.effect(effect)
				    .views(0x3FuL)
				    .runs(RunPolicy::eOnChange, sky)
				    .reads(sky, Access::eSampled)
				    .bind("skybox", sky)
				    .provides("view-matrix")
				    .provides("skybox-sampler")
				    .writes(cube, Access::eColorWrite);

				for (auto mip = 0uL; mip < mips; ++mip) {
					const SizeRule fixed {
						.mode = SizeRule::Mode::eFixed, .bytes = bytesOf(irradiance, mip), .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
					};
					const auto out = builder_.import(
						std::format("cubeReadback{}", mip), BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
					);
					const auto edge = edgeOf(irradiance, mip);
					builder_.pass(std::format("readback{}", mip), [cube, out, mip, edge] { return makeBody<CubeCopyBody>(cube, out, mip, edge); })
					        .kind(PassKind::eTransfer)
					        .reads(cube, Access::eTransferSrc)
					        .writes(out, Access::eTransferDst);
					builder_.slot(slot("lighting")).contributes(out);
				}
			}
		};

		/** Texel `(x, y)` of `face_` as floats; `f32_` selects f32 over f16 storage. */
		std::array<float, 4> texelAt(const HostBuffer& buffer_, const bool f32_, const u32 edge_, const u32 face_, const u32 x_, const u32 y_) {
			const auto words = buffer_.words();
			const auto at = (static_cast<size_t>(face_) * edge_ * edge_ + static_cast<size_t>(y_) * edge_ + x_) * 4uz;
			std::array<float, 4> texel {};
			for (auto c = 0uz; c < 4uz; ++c) {
				texel[c] = f32_ ? std::bit_cast<float>(words[at + c]) : halfToFloat(reinterpret_cast<const u16*>(words.data())[at + c]);
			}

			return texel;
		}

		/** A sampled cube of the given shape (1px, 1 mip by default) filled with one colour, in shader-read layout; owns image, memory and views. */
		struct SkyCube {
			/** `distinct_` fills face i with `faceColour(colour_, i)` instead of `colour_`. */
			static std::array<float, 4> faceColour(const std::array<float, 4> base_, const u32 face_) {
				return { base_[0] + 0.1F * static_cast<float>(face_), base_[1] - 0.05F * static_cast<float>(face_), base_[2] + 0.05F * static_cast<float>(face_ % 3uL), 1.F };
			}

			SkyCube(ref<const sptr<graphics::Device>> device_, const std::array<float, 4> colour_, const bool distinct_ = false, const SkyShape shape_ = SkyShape { vk::Format::eR16G16B16A16Sfloat, 1uL, 1uL }) :
				shape(shape_),
				device(device_),
				blocks(device_),
				sizes(device_, [](StringView) { return 0uLL; }) {
				target = TargetExtent { .extent = math::uivec3 { shape.edge, shape.edge, 1 } };
				const ResourceDesc desc = ImageDesc {
					.format = shape.format,
					.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { shape.edge, shape.edge, 1 }, .scale = 1.F },
					.layers = 6,
					.mips = shape.mips,
					.samples = vk::SampleCountFlagBits::e1,
					.clear = None,
					.cube = true
				};
				const auto need = sizes.of(desc, target);
				block = blocks.allocate(need.size, need.alignment, need.memoryTypeBits);
				if (not block.has_value()) {
					throw std::runtime_error("SkyCube: no device memory.");
				}
				resource = sizes.create(desc, target);
				const auto vkDev = device->vkDevice();
				vkDev.bindImageMemory(resource.image, block->memory, block->offset);
				views = make_uptr<ViewCache>(device, resource.image, std::get<ImageDesc>(desc), target);
				resource.views = views.get();

				auto pool = graphics::CommandPool { device->graphicsQueue() };
				pool.setup();
				auto cmd = pool.make();
				cmd.begin();
				const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, shape.mips, 0uL, 6uL };
				const auto transition = [&](const vk::ImageLayout from_, const vk::ImageLayout to_, const vk::AccessFlags2 srcAccess_, const vk::AccessFlags2 dstAccess_) {
					const auto barrier = vk::ImageMemoryBarrier2 {
						vk::PipelineStageFlagBits2::eAllCommands, srcAccess_, vk::PipelineStageFlagBits2::eAllCommands, dstAccess_,
						from_, to_, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, resource.image, range
					};
					cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &barrier });
				};
				transition(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal, {}, vk::AccessFlagBits2::eTransferWrite);
				for (auto face = 0uL; face < 6uL; ++face) {
					const vk::ClearColorValue colour { distinct_ ? faceColour(colour_, face) : colour_ };
					const auto faceRange = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, shape.mips, face, 1uL };
					cmd.vkCommandBuffer().clearColorImage(resource.image, vk::ImageLayout::eTransferDstOptimal, &colour, 1uL, &faceRange);
				}
				transition(
					vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal, vk::AccessFlagBits2::eTransferWrite, vk::AccessFlagBits2::eShaderRead
				);
				cmd.end();
				cmd.submitWait();
				device->graphicsQueue()->vkQueue().waitIdle();
				cmd.release();
				pool.destroy();
			}

			SkyCube(ref<const SkyCube>) = delete;

			~SkyCube() {
				device->vkDevice().waitIdle();
				views.reset();
				sizes.destroy(resource);
				blocks.free(*block);
			}

			SkyShape shape;
			sptr<graphics::Device> device;
			DeviceBlockSource blocks;
			DeviceSizeQuery sizes;
			TargetExtent target {};
			Opt<DeviceBlock> block {};
			DeviceResource resource {};
			uptr<ViewCache> views {};
		};
	}

	class IblGpu :
		public ExecutorGpu {
	protected:
		BlockRegistry registry {};
		VkPipelineBackend backend {};
		ArtifactStore artifacts {};
		uptr<PipelineCache> cache {};
		uptr<CachedPipelineSource> source {};
		const FeatureSet features { feature("sceneView") };
		uptr<HostBuffer> readback {};
		EffectRef lutEffect {};

	protected:
		void SetUp() override {
			ExecutorGpu::SetUp();
			lutRuns = 0uL;
			cache = make_uptr<PipelineCache>(*_scheduler, backend, artifacts);
			source = make_uptr<CachedPipelineSource>(*cache);
			readback = make_uptr<HostBuffer>(device(), static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
			const ShaderReader reader { readShader };
			lutEffect = makeBrdfLutEffect(reader);
			ASSERT_NE(lutEffect, nullptr);
			ASSERT_TRUE(registry.add(make_uptr<BrdfIblBlock>(lutEffect, [] { ++lutRuns; })).has_value());
		}

		void TearDown() override {
			readback.reset();
			source.reset();
			cache.reset();
			backend.release();
			ExecutorGpu::TearDown();
		}

		/** Renders the cube from `sky_` through `CubeReadbackBlock` and returns one host buffer per mip; empty when the frame did not finish. */
		std::vector<uptr<HostBuffer>> readCube(const bool irradiance_, ref<const SkyCube> sky_, const u32 mips_) {
			const ShaderReader reader { readShader };
			const auto cubeEffect = irradiance_ ? makeBrdfIrradianceEffect(reader) : makeBrdfPrefilterEffect(reader);
			BlockRegistry local {};
			if (cubeEffect == nullptr || not local.add(make_uptr<CubeReadbackBlock>(cubeEffect, irradiance_, mips_)).has_value()) {
				return {};
			}

			std::vector<uptr<HostBuffer>> outs;
			ImportMap imports {};
			imports.emplace("skyEnvironment", ImportedResource { sky_.resource, 1uLL });
			for (auto mip = 0uL; mip < mips_; ++mip) {
				const auto bytes = CubeReadbackBlock::bytesOf(irradiance_, mip);
				outs.push_back(make_uptr<HostBuffer>(device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT));
				imports.emplace(std::format("cubeReadback{}", mip), ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { outs.back()->buffer.buffer }, .size = bytes }, 1uLL });
			}

			GraphRenderer renderer { makeSceneShape(), local, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			if (not pump(renderer, 0uLL, imports)) {
				return {};
			}

			device()->vkDevice().waitIdle();
			return outs;
		}

		bool pump(ref<GraphRenderer> renderer_, const u64 frame_, const ImportMap& imports_ = {}) {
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

				// a failed create never resolves, so waiting out the deadline would only hide it
				if (cache->counters().failures > 0uLL) {
					return false;
				}

				std::this_thread::yield();
			}

			return false;
		}
	};

	TEST_F(IblGpu, LutMatchesLegacy) {
		BlockRegistry readbackRegistry {};
		ASSERT_TRUE(readbackRegistry.add(make_uptr<LutReadbackBlock>(lutEffect, [this] { ++lutRuns; })).has_value());
		GraphRenderer renderer { makeSceneShape(), readbackRegistry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ImportMap imports {};
		imports.emplace("lutReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback->buffer.buffer }, .size = static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL }, 1uLL });
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		device()->vkDevice().waitIdle();

		const auto words = readback->words();
		const auto* texels = reinterpret_cast<ptr<const u16>>(words.data());
		float worst = 0.F;
		for (u32 y = 3; y < brdfLutSize; y += 11) {
			for (u32 x = 3; x < brdfLutSize; x += 11) {
				const auto u = (static_cast<float>(x) + 0.5F) / brdfLutSize;
				const auto v = (static_cast<float>(y) + 0.5F) / brdfLutSize;
				const auto [rx, ry] = lutReference(u, v);
				const auto at = (static_cast<size_t>(y) * brdfLutSize + x) * 2uz;
				worst = std::max({ worst, std::abs(halfToFloat(texels[at]) - rx), std::abs(halfToFloat(texels[at + 1]) - ry) });
			}
		}

		std::println("brdf lut max error: {}", worst);
		EXPECT_LT(worst, 1e-3F);
		EXPECT_TRUE(validation().messages().empty());
		ASSERT_EQ(lutRuns.load(), 1uL);
	}

	TEST_F(IblGpu, RendersLutThroughCache) {
		BlockRegistry readbackRegistry {};
		ASSERT_TRUE(readbackRegistry.add(make_uptr<LutReadbackBlock>(lutEffect, [this] { ++lutRuns; })).has_value());
		GraphRenderer renderer { makeSceneShape(), readbackRegistry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ImportMap imports {};
		imports.emplace("lutReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback->buffer.buffer }, .size = static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL }, 1uLL });
		ASSERT_TRUE(pump(renderer, 0uLL, imports));
		device()->vkDevice().waitIdle();
		ASSERT_EQ(lutRuns.load(), 1uL);

		// Through the cache: every pipeline is resolved by now, so the next frame skips nothing, and one pass desc means one driver create.
		FrameResult next {};
		std::atomic<u32> done { 0uL };
		onFiber(
			[&] {
				next = renderer.frame(
					FrameTarget { .key = 1uLL, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, 1uLL, SwitchState {}, imports
				);
				++done;
			}
		);
		ASSERT_TRUE(eventually(done, 1uL));
		EXPECT_EQ(next.skipped, 0uL);
		EXPECT_EQ(cache->counters().driverCreates, 1uL);
	}

	/** hitsT1a only counts a hit whose backend left `capture` empty, i.e. one that built from the stored artifact without composing. */
	TEST_F(IblGpu, LutFromStoredArtifactMatchesMissBuild) {
		const auto renderLut = [this](ref<std::vector<u32>> out_) {
			BlockRegistry readbackRegistry {};
			EXPECT_TRUE(readbackRegistry.add(make_uptr<LutReadbackBlock>(lutEffect, [] {})).has_value());
			GraphRenderer renderer { makeSceneShape(), readbackRegistry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			ImportMap imports {};
			imports.emplace(
				"lutReadback",
				ImportedResource {
					DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { readback->buffer.buffer }, .size = static_cast<u64>(brdfLutSize) * brdfLutSize * 4uLL }, 1uLL
				}
			);
			const auto rendered = pump(renderer, 0uLL, imports);
			device()->vkDevice().waitIdle();
			const auto words = readback->words();
			out_.assign(words.begin(), words.end());
			return rendered;
		};

		std::vector<u32> missLut {};
		ASSERT_TRUE(renderLut(missLut));
		EXPECT_EQ(cache->counters().hitsT1a, 0uLL);

		source.reset();
		cache.reset();
		cache = make_uptr<PipelineCache>(*_scheduler, backend, artifacts);
		source = make_uptr<CachedPipelineSource>(*cache);

		std::vector<u32> hitLut {};
		ASSERT_TRUE(renderLut(hitLut));
		EXPECT_EQ(cache->counters().hitsT1a, 1uLL);
		EXPECT_EQ(cache->counters().failures, 0uLL);
		EXPECT_EQ(hitLut, missLut);

		const auto* texels = reinterpret_cast<ptr<const u16>>(hitLut.data());
		float worst = 0.F;
		for (u32 y = 3; y < brdfLutSize; y += 11) {
			for (u32 x = 3; x < brdfLutSize; x += 11) {
				const auto [rx, ry] = lutReference((static_cast<float>(x) + 0.5F) / brdfLutSize, (static_cast<float>(y) + 0.5F) / brdfLutSize);
				const auto at = (static_cast<size_t>(y) * brdfLutSize + x) * 2uz;
				worst = std::max({ worst, std::abs(halfToFloat(texels[at]) - rx), std::abs(halfToFloat(texels[at + 1]) - ry) });
			}
		}

		EXPECT_LT(worst, 1e-3F);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, SkyCubeImportHasViews) {
		const SkyCube sky { device(), { 0.2F, 0.4F, 0.6F, 1.F } };
		ImportMap imports {};
		imports.emplace("skyEnvironment", ImportedResource { sky.resource, 1uLL });
		const auto& imported = imports.at("skyEnvironment").resource;
		ASSERT_NE(imported.views, nullptr);
		EXPECT_TRUE(imported.views->get(whole(ResourceHandle { 0 })));
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, LutRendersOnce) {
		GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		for (auto i = 0; i < 4; ++i) {
			ASSERT_TRUE(pump(renderer, static_cast<u64>(i)));
		}

		device()->vkDevice().waitIdle();
		EXPECT_EQ(lutRuns.load(), 1uL);
	}

	TEST_F(IblGpu, PrefilterIsScopedPerSceneView) {
		const ShaderReader reader { readShader };
		std::atomic<u32> lut { 0uL };
		std::atomic<u32> prefilter { 0uL };
		std::atomic<u32> irradiance { 0uL };
		BlockRegistry local {};
		const auto lutEffect = makeBrdfLutEffect(reader);
		const auto prefilterEffect = makeBrdfPrefilterEffect(reader);
		const auto irradianceEffect = makeBrdfIrradianceEffect(reader);
		ASSERT_NE(prefilterEffect, nullptr);
		ASSERT_NE(irradianceEffect, nullptr);
		ASSERT_TRUE(
			local.add(
				make_uptr<BrdfIblBlock>(
					lutEffect,
					[&lut] { ++lut; },
					prefilterEffect,
					irradianceEffect,
					[&prefilter] { ++prefilter; },
					[&irradiance] { ++irradiance; },
					SkyShape { vk::Format::eR16G16B16A16Sfloat, 1uL, 1uL }
				)
			).has_value()
		);

		GraphRenderer renderer { makeSceneShape(), local, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const SkyCube skyA { device(), { 0.2F, 0.4F, 0.6F, 1.F } };
		const SkyCube skyB { device(), { 0.6F, 0.4F, 0.2F, 1.F } };
		const auto frameOf = [&](const u64 key_, const u64 identity_, const u64 frame_) {
			const auto deadline = std::chrono::steady_clock::now() + testDeadline;
			while (std::chrono::steady_clock::now() < deadline) {
				std::atomic<u32> done { 0uL };
				FrameResult result {};
				onFiber(
					[&] {
						ImportMap imports;
						imports.emplace("skyEnvironment", ImportedResource { identity_ == 11uLL ? skyA.resource : skyB.resource, identity_ });
						result = renderer.frame(
							FrameTarget { .key = key_, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame_, SwitchState {}, std::move(imports)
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

				// a failed create never resolves, so waiting out the deadline would only hide it
				if (cache->counters().failures > 0uLL) {
					return false;
				}

				std::this_thread::yield();
			}

			return false;
		};

		ASSERT_TRUE(frameOf(1uLL, 11uLL, 0uLL));
		ASSERT_TRUE(frameOf(2uLL, 22uLL, 1uLL));
		ASSERT_TRUE(frameOf(1uLL, 11uLL, 2uLL));
		ASSERT_TRUE(frameOf(2uLL, 22uLL, 3uLL));
		device()->vkDevice().waitIdle();
		EXPECT_EQ(lut.load(), 1uL);
		EXPECT_EQ(prefilter.load(), 2uL);
		EXPECT_EQ(irradiance.load(), 2uL);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, MismatchedSkyImportThrows) {
		const ShaderReader reader { readShader };
		const auto prefilterEffect = makeBrdfPrefilterEffect(reader);
		const auto irradianceEffect = makeBrdfIrradianceEffect(reader);
		BlockRegistry local {};
		const auto declared = SkyShape { vk::Format::eR16G16B16A16Sfloat, 1uL, 1uL };
		ASSERT_TRUE(
			local.add(make_uptr<BrdfIblBlock>(makeBrdfLutEffect(reader), BrdfLutPass::OnRecord {}, prefilterEffect, irradianceEffect, BrdfCubePass::OnRecord {}, BrdfCubePass::OnRecord {}, declared)).has_value()
		);
		// two mips against the declared one
		const SkyCube sky { device(), { 0.2F, 0.4F, 0.6F, 1.F }, false, SkyShape { declared.format, 2uL, 2uL } };

		GraphRenderer renderer { makeSceneShape(), local, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		// the first frames only compile; the check runs once the graph is active
		auto threw = false;
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		for (auto frame = 0uLL; not threw && std::chrono::steady_clock::now() < deadline; ++frame) {
			std::atomic<u32> done { 0uL };
			std::atomic<bool> caught { false };
			onFiber(
				[&] {
					try {
						ImportMap imports;
						imports.emplace("skyEnvironment", ImportedResource { sky.resource, 1uLL });
						std::ignore = renderer.frame(FrameTarget { .key = 1uLL, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame, SwitchState {}, std::move(imports));
					} catch (const std::invalid_argument&) {
						caught = true;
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

		EXPECT_TRUE(threw);
		device()->vkDevice().waitIdle();
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, PrefilterMip0MatchesSky) {
		const std::array<float, 4> colour { 0.2F, 0.4F, 0.6F, 1.F };
		const SkyCube sky { device(), colour, true };
		const auto outs = readCube(false, sky, 1uL);
		ASSERT_EQ(outs.size(), 1uz);

		float worst = 0.F;
		for (auto f = 0uL; f < 6uL; ++f) {
			const auto expected = SkyCube::faceColour(colour, f);
			const auto got = texelAt(*outs[0], false, brdfPrefilterSize, f, brdfPrefilterSize / 2uL, brdfPrefilterSize / 2uL);
			for (auto c = 0uz; c < 4uz; ++c) {
				const auto error = std::abs(got[c] - expected[c]);
				worst = std::max(worst, error);
				EXPECT_LT(error, 1e-2F) << "face " << f << " channel " << c << " got " << got[c] << " want " << expected[c];
			}
		}

		std::println("prefilter mip 0 max error: {}", worst);
		EXPECT_LT(worst, 1e-2F);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, PrefilterMipsMatchUniformSky) {
		const std::array<float, 4> colour { 0.2F, 0.4F, 0.6F, 1.F };
		const SkyCube sky { device(), colour };
		const auto outs = readCube(false, sky, brdfPrefilterMips);
		ASSERT_EQ(outs.size(), static_cast<size_t>(brdfPrefilterMips));

		float worst = 0.F;
		for (auto mip = 0uL; mip < brdfPrefilterMips; ++mip) {
			const auto edge = brdfPrefilterSize >> mip;
			float worstMip = 0.F;
			for (auto f = 0uL; f < 6uL; ++f) {
				for (const auto at : { std::pair { edge / 2uL, edge / 2uL }, std::pair { 0uL, 0uL } }) {
					const auto got = texelAt(*outs[mip], false, edge, f, at.first, at.second);
					for (auto c = 0uz; c < 4uz; ++c) {
						const auto error = std::abs(got[c] - colour[c]);
						worstMip = std::max(worstMip, error);
						EXPECT_LT(error, 1e-2F) << "mip " << mip << " face " << f << " texel " << at.first << "," << at.second << " channel " << c << " got " << got[c];
					}
				}
			}

			std::println("prefilter mip {} max error: {}", mip, worstMip);
			worst = std::max(worst, worstMip);
		}

		std::println("prefilter mips max error: {}", worst);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(IblGpu, IrradianceMatchesUniformSky) {
		const std::array<float, 4> colour { 0.2F, 0.4F, 0.6F, 1.F };
		const SkyCube sky { device(), colour };
		const auto outs = readCube(true, sky, 1uL);
		ASSERT_EQ(outs.size(), 1uz);

		// brdfIrrad.gen.fs.asl: PI * sum(L cos sin) / samples with sum(cos sin) over theta = 0.5 / dTheta, so the factor is PI * (1 / PI) = 1
		float worst = 0.F;
		for (auto f = 0uL; f < 6uL; ++f) {
			for (const auto at : { std::pair { brdfIrradianceSize / 2uL, brdfIrradianceSize / 2uL }, std::pair { 0uL, 0uL } }) {
				const auto got = texelAt(*outs[0], true, brdfIrradianceSize, f, at.first, at.second);
				for (auto c = 0uz; c < 3uz; ++c) {
					const auto error = std::abs(got[c] - colour[c]);
					worst = std::max(worst, error);
					EXPECT_LT(error, 2e-2F) << "face " << f << " texel " << at.first << "," << at.second << " channel " << c << " got " << got[c];
				}
			}
		}

		std::println("irradiance max error: {}", worst);
		EXPECT_TRUE(validation().messages().empty());
	}

	namespace {
		/** Records one `beginRendering` through a `PassContext` and returns the mask the command buffer holds. */
		[[nodiscard]] u32 recordedViewMask(
			ref<DeviceBlockSource> source_,
			const ref<const FixedState> fixed_,
			const u32 maxViews_,
			const u32 mask_,
			sptr<graphics::Device> device_
		) {
			Declaration decl {};
			ExpandedGraph graph {};
			graph.declaration = decl;
			auto spans = lifetimes(order(graph), graph);
			auto compiled = Arci<CompiledGraph>::create(
				GraphKey {}, std::move(graph), Vector<PassHandle> {}, std::move(spans), FrameBarriers {}, Vector<SwitchRange> {}, Vector<FixedState> {}
			);
			ResourcePool resources { source_ };
			constexpr TargetExtent extent { math::uivec3 { 256, 256, 1 } };
			FrameState state { device_, resources, compiled, [](StringView) { return 0uLL; }, extent };

			engine::render::cmd::RenderCommandBuffer commands {};
			PassContext context { state, commands, nullptr, fixed_, maxViews_, 0uLL };
			engine::render::cmd::RenderingInfo info {};
			info.colors.push_back(engine::render::cmd::RenderingAttachment {});
			info.viewMask = mask_;
			commands.begin();
			context.beginRendering(std::move(info));
			commands.end();

			u32 recorded = ~0uL;
			for (auto node = commands.root(); node != nullptr; node = node->next) {
				if (node->kind == engine::render::cmd::indexOf<engine::render::cmd::BeginRenderingRCmd, engine::render::cmd::CommandSet>) {
					recorded = static_cast<ptr<const engine::render::cmd::BeginRenderingRCmd>>(node.get())->info.viewMask;
				}
			}

			return recorded;
		}
	}

	TEST_F(IblGpu, BeginRenderingFillsViewMask) {
		DeviceBlockSource blocks { device() };
		FixedState fixed {};
		fixed.colorFormats = { graphics::TextureFormat::eR16G16B16A16Sfloat };
		fixed.viewMask = 0x3FuL;
		EXPECT_EQ(recordedViewMask(blocks, fixed, 0uL, 0uL, device()), 0x3FuL);
		EXPECT_EQ(recordedViewMask(blocks, fixed, 0uL, 0x3FuL, device()), 0x3FuL);
	}

	TEST_F(IblGpu, BeginRenderingKeepsRecordTimeViewMask) {
		DeviceBlockSource blocks { device() };
		FixedState fixed {};
		fixed.colorFormats = { graphics::TextureFormat::eR16G16B16A16Sfloat };
		EXPECT_EQ(recordedViewMask(blocks, fixed, 4uL, 0x3uL, device()), 0x3uL);
		EXPECT_EQ(recordedViewMask(blocks, fixed, 4uL, 0xFuL, device()), 0xFuL);
	}
}
