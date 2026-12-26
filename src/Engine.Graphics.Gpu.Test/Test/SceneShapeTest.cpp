#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/SceneGpu.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		using InstancePool = graphics::SparseInstancePooled<math::mat4>;

		void bindPool(ref<MaterialScene> scene_, ref<InstancePool> pool_);
		float centreDelta(const std::array<float, 3>& a_, const std::array<float, 3>& b_);
		math::mat4 movedBy(const float x_);
	}

	TEST_F(SceneGpu, SceneViewSourceFillsDistinctMaterialFallbacks) {
		SceneViewSource source { device() };
		ImportMap imports {};
		Settings settings {};
		source.fill(targetKey, SceneViewFrame {}, imports, settings);

		const auto& fallbacks = source.textures()->fallbacks;
		EXPECT_NE(fallbacks[0], 0uLL);
		EXPECT_NE(fallbacks[1], 0uLL);
		EXPECT_NE(fallbacks[2], 0uLL);
		EXPECT_NE(fallbacks[0], fallbacks[1]);
		EXPECT_NE(fallbacks[1], fallbacks[2]);
		EXPECT_NE(fallbacks[0], fallbacks[2]);

		// albedo magenta, flat normal, AO/roughness/metalness (1, .5, 0); rounding may differ by one
		constexpr std::array<std::array<u32, 4>, 3> expected {
			std::array<u32, 4> { 255uL, 0uL, 255uL, 255uL }, std::array<u32, 4> { 128uL, 128uL, 255uL, 255uL },
			std::array<u32, 4> { 255uL, 128uL, 0uL, 255uL }
		};
		for (auto i = 0uz; i < expected.size(); ++i) {
			HostBuffer out { device(), 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
			const auto image = source.fallbackImage(i);
			const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };

			auto pool = graphics::CommandPool { device()->graphicsQueue() };
			pool.setup();
			auto cmd = pool.make();
			cmd.begin();
			const auto toSrc = vk::ImageMemoryBarrier2 {
				vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eShaderRead, vk::PipelineStageFlagBits2::eTransfer,
				vk::AccessFlagBits2::eTransferRead, vk::ImageLayout::eShaderReadOnlyOptimal, vk::ImageLayout::eTransferSrcOptimal,
				vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, image, range
			};
			cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 0uL, nullptr, 1uL, &toSrc });
			const auto region = vk::BufferImageCopy {
				0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
				vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { 1uL, 1uL, 1uL }
			};
			cmd.vkCommandBuffer().copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, vk::Buffer { out.buffer.buffer }, 1uL, &region);
			const auto toHost = vk::BufferMemoryBarrier2 {
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferWrite, vk::PipelineStageFlagBits2::eHost,
				vk::AccessFlagBits2::eHostRead, vk::QueueFamilyIgnored, vk::QueueFamilyIgnored, vk::Buffer { out.buffer.buffer }, 0uLL,
				vk::WholeSize
			};
			cmd.vkCommandBuffer().pipelineBarrier2(vk::DependencyInfo { {}, 0uL, nullptr, 1uL, &toHost, 0uL, nullptr });
			cmd.end();
			cmd.submitWait();
			cmd.release();
			pool.destroy();

			/**/

			const auto texel = out.words()[0];
			for (auto channel = 0uz; channel < 4uz; ++channel) {
				const auto got = static_cast<s64>((texel >> (8uz * channel)) & 0xFFuL);
				EXPECT_LE(std::abs(got - static_cast<s64>(expected[i][channel])), 1LL) << "fallback " << i << " channel " << channel;
			}
		}

		const auto& messages = validation().messages();
		EXPECT_TRUE(messages.empty()) << (messages.empty() ? String {} : messages.front());
	}

	TEST(SceneLightUpload, DeclaresOneTransferPassAndIsIdempotent) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto inputs = SceneInputs {};

		const auto lights = importSceneLights(builder, &inputs);
		ASSERT_EQ(decl.passes.size(), 1uz);
		EXPECT_EQ(decl.passes[0].name, "sceneLightsUpload");
		ASSERT_EQ(decl.passes[0].writes.size(), 1uz);
		EXPECT_EQ(decl.passes[0].writes[0].view.handle, lights);
		EXPECT_TRUE(decl.passes[0].writes[0].access & Access::eTransferDst);

		declareSceneLightUpload(builder, lights, &inputs);
		EXPECT_EQ(decl.passes.size(), 1uz);
	}

	TEST_F(SceneGpu, EmptySceneShapeCompiles) {
		const UnitCube cube { device() };
		ImportMap imports {};
		ASSERT_TRUE(render(registry, imports, 1uL));
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, SceneShapeHasNoReadback) {
		const auto compiled = GraphCompiler {}.compile(makeSceneShape(), registry, features, Settings {}, *source);
		ASSERT_TRUE(compiled.has_value());
		EXPECT_TRUE((*compiled)->readbacks().empty());

		const auto touchesHost = [](ref<const BarrierSet> set_) {
			return std::ranges::any_of(set_.images, [](ref<const ImageBarrier> b_) { return static_cast<bool>(b_.srcStage & vk::PipelineStageFlagBits2::eHost) || static_cast<bool>(b_.dstStage & vk::PipelineStageFlagBits2::eHost); }) ||
				std::ranges::any_of(set_.buffers, [](ref<const BufferBarrier> b_) { return static_cast<bool>(b_.srcStage & vk::PipelineStageFlagBits2::eHost) || static_cast<bool>(b_.dstStage & vk::PipelineStageFlagBits2::eHost); });
		};
		const auto& barriers = (*compiled)->barriers();
		EXPECT_FALSE(std::ranges::any_of(barriers.beforePass, touchesHost));
		EXPECT_FALSE(touchesHost(barriers.frameEnd));

		GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		auto stop = ProbeStop::eFrameCap;
		awaitOnFiber(
			[&] {
				auto probe = ReadbackProbe { renderer, cache.get(), "" };
				stop = probe.run(2uL, FrameTarget { .key = targetKey, .extent = extentOf(sceneSide), .slot = 0uL }, features, ImportMap {});
			}
		);
		EXPECT_EQ(stop, ProbeStop::eDelivered);
		EXPECT_EQ(renderer.counters().ringAllocations, 0uLL);
	}

	TEST_F(SceneGpu, ReadbackSeesWhatABlockWroteToSceneColor) {
		ASSERT_TRUE(registry.add(make_uptr<ClearSceneColorBlock>()).has_value());
		features.push_back(feature("sceneClear"));

		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
		const auto out = readImage(registry, ImportMap {}, "sceneColor", bytes, 2uL);
		ASSERT_NE(out, nullptr);

		// RGBA16F (0.5, 0.25, 0.75, 1.0) = 0x3800, 0x3400, 0x3A00, 0x3C00
		const auto words = out->words();
		for (auto pixel = 0uz; pixel < static_cast<size_t>(sceneSide) * sceneSide; ++pixel) {
			ASSERT_EQ(words[pixel * 2uz + 0uz], 0x34003800uL) << "pixel " << pixel;
			ASSERT_EQ(words[pixel * 2uz + 1uz], 0x3C003A00uL) << "pixel " << pixel;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	// Two slots of one target alternate with their own readback: the device-wide transient pool recycles between them.
	namespace {
		using LightPool = graphics::SparseInstancePooled<graphics::GlslLight>;

		/** The scene centre of the two slots with the pool's light zeroed, and of a zeroed readback. */
		struct DarkReference {
			std::array<float, 3> dark;
			std::array<float, 3> blank;
		};

		/** Two frame slots of one target, each clearing `sceneColor` to its own colour and reading it back into its own buffer. */
		class TwoSlotScene :
			public SceneGpu {
		protected:
			static constexpr u64 bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
			// RGBA16F words: (g << 16 | r) and (a << 16 | b)
			static constexpr std::array<std::array<float, 4>, 2uz> colours {
				std::array { 0.5F, 0.25F, 0.75F, 1.F },
				std::array { 0.25F, 0.5F, 1.F, 0.5F }
			};
			static constexpr std::array<std::array<u32, 2uz>, 2uz> words {
				std::array<u32, 2uz> { 0x34003800uL, 0x3C003A00uL },
				std::array<u32, 2uz> { 0x38003400uL, 0x38003C00uL }
			};

		protected:
			ptr<ClearSceneColorBlock> clear = nullptr;
			std::array<uptr<HostBuffer>, 2uz> outs {};
			std::array<ImportMap, 2uz> imports {};

		protected:
			void SetUp() override {
				SceneGpu::SetUp();
				auto block = make_uptr<ClearSceneColorBlock>();
				clear = block.get();
				ASSERT_TRUE(registry.add(std::move(block)).has_value());

				features.push_back(feature("sceneClear"));
				ASSERT_TRUE(registry.add(make_uptr<SceneReadbackBlock>(false, sceneSide, sceneSide, bytes)).has_value());

				features.push_back(feature("sceneReadback"));

				for (auto slot = 0uz; slot < 2uz; ++slot) {
					outs[slot] = make_uptr<HostBuffer>(device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
					imports[slot].emplace(
						"sceneReadback",
						ImportedResource {
							DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { outs[slot]->buffer.buffer }, .size = bytes },
							contentSerial()
						}
					);
				}
			}

			void TearDown() override {
				outs = {};
				SceneGpu::TearDown();
			}

			/** One frame in `slot_`, recorded with that slot's clear colour. */
			bool frameOf(ref<GraphRenderer> renderer_, const u64 frame_, const u32 slot_, ref<const FrameSync> sync_ = noSync) {
				clear->colour = colours[slot_];
				return pump(renderer_, frame_, imports[slot_], Settings {}, sync_, slot_);
			}

			/** Registers the readback block on `scene_` and points both slots' imports at it. */
			void readbackScene(ref<MaterialScene> scene_);

			/** One frame in `slot_`, recorded with the pool's current light upload. */
			bool recordLit(ref<GraphRenderer> renderer_, ref<LightPool> pool_, ref<MaterialScene> scene_, u64 frame_, u32 slot_, ref<const FrameSync> sync_ = noSync);

			/** Records frames 0 and 1 with the pool's only light zeroed, then zeroes both outputs. */
			void darkReference(ref<GraphRenderer> renderer_, ref<LightPool> pool_, ref<MaterialScene> scene_, ref<DarkReference> out_);

			[[nodiscard]] static graphics::GlslLight litLight();

			[[nodiscard]] bool holds(const u32 slot_) const {
				const auto out = outs[slot_]->words();
				for (auto pixel = 0uz; pixel < static_cast<size_t>(sceneSide) * sceneSide; ++pixel) {
					if (out[pixel * 2uz + 0uz] != words[slot_][0uz] || out[pixel * 2uz + 1uz] != words[slot_][1uz]) {
						return false;
					}
				}

				return true;
			}
		};
	}

	TEST_F(TwoSlotScene, TwoSlotsKeepTransientsApart) {
		auto renderer = GraphRenderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		for (auto frame = 0uLL; frame < 4uLL; ++frame) {
			ASSERT_TRUE(frameOf(renderer, frame, static_cast<u32>(frame % 2uLL)));
		}

		device()->vkDevice().waitIdle();
		EXPECT_TRUE(holds(0uL));
		EXPECT_TRUE(holds(1uL));
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(TwoSlotScene, SecondFrameRecordsWhileFirstRuns) {
		auto renderer = GraphRenderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ASSERT_TRUE(frameOf(renderer, 0uLL, 0uL));

		device()->vkDevice().waitIdle();
		for (const auto& out : outs) {
			std::ranges::fill(out->words(), 0uL);
		}

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(frameOf(renderer, 2uLL, 0uL, gated));
		// the other slot records its first frame and submits while the first frame is still held; the held frame has written nothing yet
		ASSERT_TRUE(frameOf(renderer, 3uLL, 1uL));
		EXPECT_EQ(outs[0]->words()[0uz], 0uL);

		hold.release();
		device()->vkDevice().waitIdle();
		EXPECT_TRUE(holds(0uL));
		EXPECT_TRUE(holds(1uL));
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, DepthClearsToOne) {
		ASSERT_TRUE(registry.add(make_uptr<render::graph::DepthBlock>(sceneColorFormat)).has_value());
		features.push_back(feature("sceneDepth"));

		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 4uLL;
		const auto out = readImage(registry, ImportMap {}, "sceneDepth", bytes, 2uL);
		ASSERT_NE(out, nullptr);

		const auto words = out->words();
		for (auto pixel = 0uz; pixel < static_cast<size_t>(sceneSide) * sceneSide; ++pixel) {
			ASSERT_EQ(words[pixel], std::bit_cast<u32>(1.F)) << "pixel " << pixel;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	namespace {
		[[nodiscard]] float halfToFloat(const u16 h_) {
			const auto e = (h_ >> 10) & 0x1F;
			const auto m = static_cast<float>(h_ & 0x3FF);
			const auto s = (h_ & 0x8000) != 0 ? -1.F : 1.F;
			if (e == 0) {
				return s * std::ldexp(m, -24);
			}

			return s * std::ldexp(1.F + m / 1024.F, static_cast<int>(e) - 15);
		}

		[[nodiscard]] std::array<float, 3> centreOf(ref<const HostBuffer> out_) {
			const auto texels = reinterpret_cast<const u16*>(out_.words().data());
			const auto at = (static_cast<size_t>(sceneSide / 2uL) * sceneSide + sceneSide / 2uL) * 4uz;
			return { halfToFloat(texels[at]), halfToFloat(texels[at + 1uz]), halfToFloat(texels[at + 2uz]) };
		}

		[[nodiscard]] std::array<float, 3> centreOf(ref<const ReadbackData> out_) {
			const auto texels = reinterpret_cast<const u16*>(out_.words().data());
			const auto at = (static_cast<size_t>(sceneSide / 2uL) * sceneSide + sceneSide / 2uL) * 4uz;
			return { halfToFloat(texels[at]), halfToFloat(texels[at + 1uz]), halfToFloat(texels[at + 2uz]) };
		}

		/** CPU mirror of `sky.fs.asl`: tonemapAces, then gamma 1/2.2. */
		[[nodiscard]] float skyOf(const float src_) {
			const auto aces = std::clamp((src_ * (2.51F * src_ + 0.03F)) / (src_ * (2.43F * src_ + 0.59F) + 0.14F), 0.F, 1.F);
			return std::pow(aces, 1.F / 2.2F);
		}
	}

	namespace {
		void TwoSlotScene::readbackScene(ref<MaterialScene> scene_) {
			ASSERT_TRUE(scene_.registry.add(make_uptr<SceneReadbackBlock>(false, sceneSide, sceneSide, bytes)).has_value());
			features = scene_.features;
			features.push_back(feature("sceneReadback"));
			for (auto slot = 0uz; slot < 2uz; ++slot) {
				imports[slot] = scene_.imports;
				imports[slot].emplace(
					"sceneReadback",
					ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { outs[slot]->buffer.buffer }, .size = bytes }, 1uLL }
				);
			}
		}

		bool TwoSlotScene::recordLit(ref<GraphRenderer> renderer_, ref<LightPool> pool_, ref<MaterialScene> scene_, const u64 frame_, const u32 slot_, ref<const FrameSync> sync_) {
			auto uploads = pool_.takeUploads();
			imports[slot_].insert_or_assign(
				"sceneLights",
				ImportedResource {
					DeviceResource {
						.image = vk::Image {},
						.buffer = uploads.target,
						.size = static_cast<u64>(sceneLightCapacity) * sizeof(graphics::GlslLight)
					},
					uploads.generation
				}
			);
			scene_.inputs.lightUploads = std::move(uploads);
			return pump(renderer_, frame_, imports[slot_], Settings {}, sync_, slot_);
		}

		void TwoSlotScene::darkReference(ref<GraphRenderer> renderer_, ref<LightPool> pool_, ref<MaterialScene> scene_, ref<DarkReference> out_) {
			std::ignore = pool_.acquire(0uL);

			// the dark reference: the pool's only light is all zero
			pool_.write(0uL, graphics::GlslLight {});
			ASSERT_TRUE(recordLit(renderer_, pool_, scene_, 0uLL, 0uL));
			device()->vkDevice().waitIdle();
			out_.dark = centreOf(*outs[0]);
			std::ranges::fill(outs[0]->words(), 0uL);
			std::ranges::fill(outs[1]->words(), 0uL);
			out_.blank = centreOf(*outs[0]);
			ASSERT_GT(centreDelta(out_.dark, out_.blank), 1e-3F);
		}

		graphics::GlslLight TwoSlotScene::litLight() {
			auto light = graphics::GlslLight {};
			light.luminance = math::fvec4 { 1.F, 1.F, 1.F, 1.F };
			light.direction = math::fvec4 { FixedCamera {}.light.x, FixedCamera {}.light.y, FixedCamera {}.light.z, 0.F };
			light.limit = 0.F;
			return light;
		}
	}

	TEST_F(SceneGpu, SkyMatchesFaceColours) {
		const ShaderReader reader { readShader };
		const auto effect = makeSkyEffect(reader);
		ASSERT_NE(effect, nullptr);

		const SkyCube sky { device(), { 0.2F, 0.4F, 0.6F, 1.F }, true };
		SceneInputs inputs {};
		// the engine's own eye applies the Vulkan view intermediate (+Z forward)
		graphics::scene::SceneViewEye eye {};
		eye.updateProjection(math::perspective(math::pih_f, 1.F, .1F, 512.F));
		inputs.projection = eye.getProjectionMatrix();
		ImportMap imports {};
		imports.emplace("skyEnvironment", ImportedResource { sky.resource, 1uLL });
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		// identity looks down +Z; a yaw turns the view to -X
		const std::array views { math::mat4::make_identity(), math::mat4::make_identity().rotate(glm::radians(90.F), math::vec3_yaw) };
		const std::array faces { 4uL, 1uL };
		for (auto i = 0uz; i < views.size(); ++i) {
			inputs.view = views[i];

			BlockRegistry local {};
			ASSERT_TRUE(local.add(make_uptr<render::graph::DepthBlock>(sceneColorFormat)).has_value());
			ASSERT_TRUE(local.add(make_uptr<SkyBlock>(effect, sky.shape, &inputs, sceneColorFormat)).has_value());
			features = FeatureSet {};
			features.push_back(feature("sceneDepth"));
			features.push_back(feature("sceneSky"));

			const auto out = readImage(local, imports, "sceneColor", bytes, 2uL);
			ASSERT_NE(out, nullptr);

			const auto texels = reinterpret_cast<const u16*>(out->words().data());
			const auto at = (static_cast<size_t>(sceneSide / 2uL) * sceneSide + sceneSide / 2uL) * 4uz;
			const auto expected = SkyCube::faceColour({ 0.2F, 0.4F, 0.6F, 1.F }, faces[i]);
			for (auto c = 0uz; c < 3uz; ++c) {
				EXPECT_NEAR(halfToFloat(texels[at + c]), skyOf(expected[c]), 1e-2F) << "view " << i << " channel " << c;
			}
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	namespace {
		/** `computeDirectionalCascades` for `FixedCamera`, captured after the textual move out of TmpDirectionalShadowPass (equivalence checked by diff). */
		constexpr std::array<float, graphics::cascadeCount> goldenDepth { 0x1.0d83a8p+1F, 0x1.77753cp+2F, 0x1.05fc88p+4F, 0x1.8p+5F };
		constexpr std::array<std::array<float, 16>, graphics::cascadeCount> goldenViewProj { {
			{ -0x1.5bdfbap-6F, 0x1.eae0ep-6F, 0x1.61fa3ep-8F, 0x0p+0F, 0x0p+0F, 0x1.a96d9p-7F, -0x1.26fb32p-6F, 0x0p+0F,
			  0x1.04e7cep-5F, 0x1.474094p-6F, 0x1.d7f85p-9F, 0x0p+0F, -0x1.e60964p-3F, -0x1.30d10ap-3F, 0x1.e4863p-2F, 0x1p+0F },
			{ -0x1.ae878ap-8F, 0x1.2fc18cp-7F, 0x1.b6155p-10F, 0x0p+0F, 0x0p+0F, 0x1.07415ap-8F, -0x1.6d11cp-8F, 0x0p+0F,
			  0x1.42e5a8p-7F, 0x1.950212p-8F, 0x1.240e36p-10F, 0x0p+0F, -0x1.6efaa4p-2F, -0x1.cc4ccap-3F, 0x1.d68254p-2F, 0x1p+0F },
			{ -0x1.246e56p-9F, 0x1.9ca4dep-9F, 0x1.298fd6p-11F, 0x0p+0F, 0x0p+0F, 0x1.659ff4p-10F, -0x1.efefb6p-10F, 0x0p+0F,
			  0x1.b6a586p-9F, 0x1.131892p-9F, 0x1.8cbfc4p-12F, 0x0p+0F, -0x1.841cbp-2F, -0x1.e6ce8ep-3F, 0x1.d41ebp-2F, 0x1p+0F },
			{ -0x1.86f4dp-11F, 0x1.13d5e8p-10F, 0x1.8dd0d4p-13F, 0x0p+0F, 0x0p+0F, 0x1.de1d7p-12F, -0x1.4b835ap-11F, 0x0p+0F,
			  0x1.25379ep-10F, 0x1.6fc7ep-11F, 0x1.0935e2p-13F, 0x0p+0F, -0x1.85c1dap-2F, -0x1.e8decap-3F, 0x1.d3ef1p-2F, 0x1p+0F }
		} };

		class ShadowLayerCopyBody final :
			public PassBody {
		public:
			ShadowLayerCopyBody(const ResourceHandle shadow_, const ResourceHandle out_, const u32 layer_) :
				shadow(shadow_),
				out(out_),
				layer(layer_) {}

		public:
			ResourceHandle shadow;
			ResourceHandle out;

			u32 layer;

		public:
			void record(ref<PassContext> context_) override {
				context_.commands().copy(
					ResourceView { shadow, Range { 0uL, 1uL }, Range { layer, 1uL }, vk::ImageAspectFlagBits::eDepth }, out, directionalShadowEdge, directionalShadowEdge, 1u
				);
			}
		};

		/** Declares `shadowDir` like every shadow block and copies one layer of it into the imported buffer `shadowReadback`. */
		class ShadowReadbackBlock final :
			public EffectBlock {
		public:
			explicit ShadowReadbackBlock(const u32 layer_) :
				layer(layer_) {}

		public:
			u32 layer;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "shadow-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("shadowReadback"));
				const auto shadow = declareShadowMap(builder_);

				const SizeRule fixed {
					.mode = SizeRule::Mode::eFixed,
					.bytes = static_cast<u64>(directionalShadowEdge) * directionalShadowEdge * 4uLL,
					.stride = 0uLL,
					.countName = {},
					.capacity = 0uLL,
					.growth = 1.F
				};
				const auto out = builder_.import(
					"shadowReadback", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
				);
				builder_.pass("shadowReadback", [shadow, out, l = layer] { return makeBody<ShadowLayerCopyBody>(shadow, out, l); })
				        .kind(PassKind::eTransfer)
				        .reads(shadow, Access::eTransferSrc)
				        .writes(out, Access::eTransferDst);
				builder_.slot(slot("present")).contributes(out);
			}
		};
	}

	TEST_F(SceneGpu, CascadesMatchLegacyMath) {
		const FixedCamera camera {};
		const auto shadow = graphics::computeDirectionalCascades(camera.view, camera.projection, camera.light);
		for (auto c = 0uz; c < graphics::cascadeCount; ++c) {
			EXPECT_FLOAT_EQ(shadow.cascadeDepth[c], goldenDepth[c]) << "cascade " << c;
			for (auto i = 0uz; i < 16uz; ++i) {
				EXPECT_FLOAT_EQ(shadow.shadowViewProj[c][i / 4uz][i % 4uz], goldenViewProj[c][i]) << "cascade " << c << " element " << i;
			}
		}
	}

	TEST_F(SceneGpu, ShadowCascadesHoldCasterDepth) {
		// a padded vertex stride (+16 bytes) must draw the same cube: the bound stride comes from the view
		for (const auto padding : { 0uLL, 16uLL }) {
			const ShaderReader reader { readShader };
			const auto effect = makeDirectionalShadowEffect(reader);
			ASSERT_NE(effect, nullptr);

			const FixedCamera camera {};
			const UnitCube cube { device(), padding };
			SceneInputs inputs {};
			inputs.view = camera.view;
			inputs.projection = camera.projection;
			inputs.lightDirection = camera.light;
			inputs.draws.push_back(SceneDraw { &cube.vertexView, &cube.indexView, 36uL, 0uL, nullptr });
			inputs.instanceCount = 1uL;

			const auto cascades = graphics::computeDirectionalCascades(camera.view, camera.projection, camera.light);
			inputs.sunShadow = cascades;

			ImportMap imports {};
			imports.emplace(
				"sceneInstances",
				ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { cube.instances.buffer.buffer }, .size = 16uLL * sizeof(float) }, 1uLL }
			);

			const auto bytes = static_cast<u64>(directionalShadowEdge) * directionalShadowEdge * 4uLL;
			for (auto layer = 0uL; layer < graphics::cascadeCount; ++layer) {
				BlockRegistry local {};
				ASSERT_TRUE(local.add(make_uptr<DirectionalShadowBlock>(effect, &inputs)).has_value());
				ASSERT_TRUE(local.add(make_uptr<ShadowReadbackBlock>(layer)).has_value());
				features = FeatureSet {};
				features.push_back(feature("sceneShadow"));
				features.push_back(feature("shadowReadback"));

				auto out = make_uptr<HostBuffer>(device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
				auto layerImports = imports;
				layerImports.emplace(
					"shadowReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out->buffer.buffer }, .size = bytes }, 1uLL }
				);
				ASSERT_TRUE(render(local, layerImports, 2uL)) << "layer " << layer;

				// the cube centre is the origin; Vulkan framebuffer y follows ndc y
				const auto clip = cascades.shadowViewProj[layer] * math::vec4 { 0.F, 0.F, 0.F, 1.F };
				const auto x = static_cast<u32>(std::clamp((clip.x / clip.w * .5F + .5F) * directionalShadowEdge, 0.F, static_cast<float>(directionalShadowEdge - 1uL)));
				const auto y = static_cast<u32>(std::clamp((clip.y / clip.w * .5F + .5F) * directionalShadowEdge, 0.F, static_cast<float>(directionalShadowEdge - 1uL)));

				const auto words = out->words();
				EXPECT_LT(std::bit_cast<float>(words[static_cast<size_t>(y) * directionalShadowEdge + x]), 1.F) << "layer " << layer;
				EXPECT_EQ(words[0], std::bit_cast<u32>(1.F)) << "layer " << layer;
			}

			const auto& messages = validation().messages();
			EXPECT_TRUE(messages.empty()) << (messages.empty() ? String {} : messages.front());
		}
	}


	TEST_F(TwoSlotScene, HeldFrameSamplesItsOwnCascades) {
		const ShaderReader reader { readShader };
		const auto effect = makeDirectionalShadowEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedCamera camera {};
		const UnitCube cube { device(), 0uLL };
		SceneInputs inputs {};
		inputs.view = camera.view;
		inputs.projection = camera.projection;
		inputs.lightDirection = camera.light;
		inputs.draws.push_back(SceneDraw { &cube.vertexView, &cube.indexView, 36uL, 0uL, nullptr });
		inputs.instanceCount = 1uL;

		ASSERT_TRUE(registry.add(make_uptr<DirectionalShadowBlock>(effect, &inputs)).has_value());
		ASSERT_TRUE(registry.add(make_uptr<ShadowReadbackBlock>(0uL)).has_value());
		features.push_back(feature("sceneShadow"));
		features.push_back(feature("shadowReadback"));

		const auto bytes = static_cast<u64>(directionalShadowEdge) * directionalShadowEdge * 4uLL;
		std::array<uptr<HostBuffer>, 2uz> shadowOuts {};
		for (auto slot = 0uz; slot < 2uz; ++slot) {
			shadowOuts[slot] = make_uptr<HostBuffer>(device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
			imports[slot].emplace(
				"sceneInstances",
				ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { cube.instances.buffer.buffer }, .size = 16uLL * sizeof(float) }, 1uLL }
			);
			imports[slot].emplace(
				"shadowReadback",
				ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { shadowOuts[slot]->buffer.buffer }, .size = bytes }, 1uLL }
			);
		}

		const auto a = graphics::computeDirectionalCascades(camera.view, camera.projection, camera.light);
		// clip x += 4w: cascade 0 of `b` draws nothing
		auto t = math::mat4 { 1.F };
		t[3][0] = 4.F;
		auto b = a;
		b.shadowViewProj[0] = t * a.shadowViewProj[0];

		auto renderer = GraphRenderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		inputs.sunShadow = a;
		ASSERT_TRUE(frameOf(renderer, 0uLL, 0uL));

		device()->vkDevice().waitIdle();
		for (const auto& out : shadowOuts) {
			std::ranges::fill(out->words(), 0uL);
		}

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(frameOf(renderer, 2uLL, 0uL, gated));
		inputs.sunShadow = b;
		ASSERT_TRUE(frameOf(renderer, 3uLL, 1uL));
		EXPECT_EQ(shadowOuts[0]->words()[0uz], 0uL);

		hold.release();
		device()->vkDevice().waitIdle();

		// the held frame still draws `a`'s cube; the later frame's `b` draws nothing
		const auto clip = a.shadowViewProj[0] * math::vec4 { 0.F, 0.F, 0.F, 1.F };
		const auto x = static_cast<u32>(std::clamp((clip.x / clip.w * .5F + .5F) * directionalShadowEdge, 0.F, static_cast<float>(directionalShadowEdge - 1uL)));
		const auto y = static_cast<u32>(std::clamp((clip.y / clip.w * .5F + .5F) * directionalShadowEdge, 0.F, static_cast<float>(directionalShadowEdge - 1uL)));
		EXPECT_LT(std::bit_cast<float>(shadowOuts[0]->words()[static_cast<size_t>(y) * directionalShadowEdge + x]), 1.F);
		for (const auto word : shadowOuts[1]->words()) {
			ASSERT_EQ(word, std::bit_cast<u32>(1.F));
		}

		inputs.sunShadow = {};
		EXPECT_TRUE(frameOf(renderer, 4uLL, 0uL));
		device()->vkDevice().waitIdle();
		EXPECT_TRUE(validation().messages().empty());
	}


	TEST_F(TwoSlotScene, HeldFrameKeepsItsLightCount) {
		const auto reader = ShaderReader { readShader };
		auto scene = MaterialScene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F } };
		ASSERT_NO_FATAL_FAILURE(readbackScene(scene));

		auto renderer = GraphRenderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto record = [&](const u64 frame_, const u32 slot_, ref<const FrameSync> sync_ = noSync) {
			return pump(renderer, frame_, imports[slot_], Settings {}, sync_, slot_);
		};

		// one light: the lit reference
		scene.inputs.lightInfo.lightCount = 1uL;
		ASSERT_TRUE(record(0uLL, 0uL));
		device()->vkDevice().waitIdle();
		const auto lit = centreOf(*outs[0]);
		std::ranges::fill(outs[0]->words(), 0uL);

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(record(2uLL, 0uL, gated));
		scene.inputs.lightInfo.lightCount = 0uL;
		ASSERT_TRUE(record(3uLL, 1uL));

		hold.release();
		device()->vkDevice().waitIdle();

		// the held frame keeps its one light; the later frame records none
		const auto held = centreOf(*outs[0]);
		const auto later = centreOf(*outs[1]);
		for (auto channel = 0uz; channel < 3uz; ++channel) {
			EXPECT_NEAR(held[channel], lit[channel], 1e-2F) << "channel " << channel;
		}

		EXPECT_GT(centreDelta(later, lit), 1e-2F);

		auto joined = String {};
		for (const auto& m : validation().messages()) { joined.append(m).append(" | "); }

		EXPECT_TRUE(validation().messages().empty()) << joined;
	}


	// A light released while a frame holding it is still in flight: the held frame keeps the light, the later frame sees none.
	TEST_F(TwoSlotScene, HeldFrameKeepsReleasedLight) {
		const auto reader = ShaderReader { readShader };
		auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
		ASSERT_NO_FATAL_FAILURE(readbackScene(scene));

		auto pool = graphics::SparseInstancePooled<graphics::GlslLight> { device() };
		pool.setup(sceneLightCapacity);

		auto renderer = GraphRenderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto record = [&](const u64 frame_, const u32 slot_, ref<const FrameSync> sync_ = noSync) {
			return recordLit(renderer, pool, scene, frame_, slot_, sync_);
		};

		auto reference = DarkReference {};
		ASSERT_NO_FATAL_FAILURE(darkReference(renderer, pool, scene, reference));
		const auto dark = reference.dark;
		const auto blank = reference.blank;
		pool.write(0uL, litLight());

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(record(2uLL, 0uL, gated));
		pool.release(0uL);
		ASSERT_TRUE(record(3uLL, 1uL));

		hold.release();
		device()->vkDevice().waitIdle();

		// the held frame still lights the scene; the later frame sees the zeroed slot
		const auto held = centreOf(*outs[0]);
		const auto later = centreOf(*outs[1]);
		pool.destroy();

		EXPECT_GT(centreDelta(held, dark), 1e-2F);
		EXPECT_GT(centreDelta(held, blank), 1e-2F);
		EXPECT_LT(centreDelta(later, dark), 1e-3F);

		auto joined = String {};
		for (const auto& m : validation().messages()) { joined.append(m).append(" | "); }

		EXPECT_TRUE(validation().messages().empty()) << joined;
	}


	// A pool destroyed while a frame reading its buffer is still in flight: the buffer is retired, not freed under the frame.
	TEST_F(TwoSlotScene, HeldFrameKeepsDestroyedPoolBuffer) {
		const auto reader = ShaderReader { readShader };
		auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
		ASSERT_NO_FATAL_FAILURE(readbackScene(scene));

		auto pool = graphics::SparseInstancePooled<graphics::GlslLight> { device() };
		pool.setup(sceneLightCapacity);

		auto renderer = GraphRenderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto record = [&](const u64 frame_, const u32 slot_, ref<const FrameSync> sync_ = noSync) {
			return recordLit(renderer, pool, scene, frame_, slot_, sync_);
		};

		auto reference = DarkReference {};
		ASSERT_NO_FATAL_FAILURE(darkReference(renderer, pool, scene, reference));
		const auto dark = reference.dark;
		device()->graphicsQueue()->extract();

		pool.write(0uL, litLight());

		auto hold = HostGate { device(), validation() };
		const auto gated = FrameSync { .waits = { hold.semaphore }, .waitStages = {}, .signals = {} };
		ASSERT_TRUE(record(2uLL, 0uL, gated));

		// counts every retire, the held frame's own items included; the warm-up's items drained at the waitIdle + extract above.
		// An inline free bypasses the queue, so the validation check below is its real guard
		auto* const queue = device()->graphicsQueue();
		auto runs = std::atomic<u32> { 0uL };
		queue->retire()->observe([&](const u64, const u64) { ++runs; });
		pool.destroy();
		queue->extract();
		EXPECT_EQ(runs.load(), 0uL) << "the destroyed buffer was retired while a frame reading it was held";

		hold.release();
		device()->vkDevice().waitIdle();
		queue->extract();
		queue->retire()->observe({});
		EXPECT_GE(runs.load(), 1uL) << "nothing retired after the held frame completed";

		// the held frame still lights the scene although its pool buffer was destroyed
		const auto held = centreOf(*outs[0]);

		EXPECT_GT(centreDelta(held, dark), 1e-2F);

		auto joined = String {};
		for (const auto& m : validation().messages()) { joined.append(m).append(" | "); }

		EXPECT_TRUE(validation().messages().empty()) << joined;
	}


	TEST_F(SceneGpu, MaterialPipelineArrivesInBackground) {
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F } };
		features = scene.features;

		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
		ASSERT_TRUE(scene.registry.add(make_uptr<SceneReadbackBlock>(false, sceneSide, sceneSide, bytes)).has_value());
		features.push_back(feature("sceneReadback"));
		HostBuffer out { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		scene.imports.emplace("sceneReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = bytes }, 1uLL });

		GraphRenderer renderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto frameOf = [&](const u64 frame_) {
			std::atomic<u32> done { 0uL };
			FrameResult result {};
			onFiber(
				[&] {
					result = renderer.frame(FrameTarget { .key = targetKey, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame_, SwitchState {}, scene.imports);
					++done;
				}
			);
			EXPECT_TRUE(eventually(done, 1uL));
			return result;
		};

		// the first frame cannot hold the draw: the graph compiles in the background and no pipeline exists yet
		const auto before = renderer.counters().pipelineCreations;
		const auto first = frameOf(0uLL);
		EXPECT_TRUE(not first.rendered || first.skipped > 0uL);
		EXPECT_TRUE(validation().messages().empty());

		auto frame = 1uLL;
		const auto deadline = std::chrono::steady_clock::now() + testDeadline;
		FrameResult last {};
		while (std::chrono::steady_clock::now() < deadline) {
			last = frameOf(frame++);
			if (last.rendered && last.skipped == 0uL) {
				break;
			}

			std::this_thread::yield();
		}

		ASSERT_TRUE(last.rendered && last.skipped == 0uL);

		const auto created = renderer.counters().pipelineCreations;
		last = frameOf(frame++);
		last = frameOf(frame++);
		device()->vkDevice().waitIdle();
		EXPECT_EQ(renderer.counters().pipelineCreations, created);
		// exactly one creation per effect (sky, lut, prefilter, irradiance, shadow, material), none repeated per frame
		EXPECT_EQ(created, before + 6uLL);

		// the sky is constant white, a cube centre that still reads as sky would mean no draw
		const auto centre = centreOf(out);
		const auto sky = skyOf(1.F);
		EXPECT_GT(std::abs(centre[0] - sky) + std::abs(centre[1] - sky) + std::abs(centre[2] - sky), 1e-2F);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, MaterialAlbedoSwapSwapsLitChannels) {
		const ShaderReader reader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		// same light, two albedo textures with red and green swapped: only a sampled albedo swaps the lit channels
		const std::array albedos { std::array { .8F, .4F, .2F, 1.F }, std::array { .4F, .8F, .2F, 1.F } };
		std::array<std::array<float, 3>, 2> centres {};
		for (auto i = 0uz; i < albedos.size(); ++i) {
			MaterialScene scene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F }, albedos[i] };
			features = scene.features;
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			ASSERT_NE(out, nullptr) << "albedo " << i;
			centres[i] = centreOf(*out);
		}

		// sceneColor is tone mapped, so the ratio is compressed: red and green swap with the albedo, blue keeps its value
		EXPECT_GT(centres[0][0], centres[1][0] + 1e-2F);
		EXPECT_LT(centres[0][1] + 1e-2F, centres[1][1]);
		EXPECT_NEAR(centres[0][0], centres[1][1], 1e-2F);
		EXPECT_NEAR(centres[0][1], centres[1][0], 1e-2F);
		EXPECT_NEAR(centres[0][2], centres[1][2], 1e-2F);

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, EndLeavesTargetSampled) {
		ASSERT_TRUE(registry.add(make_uptr<ClearSceneColorBlock>()).has_value());
		ASSERT_TRUE(registry.add(make_uptr<EndBlock>(sceneColorFormat)).has_value());
		features.push_back(feature("sceneClear"));
		features.push_back(feature("present"));

		// frame 1 copies the target out of the state frame 0 left it in; a wrong resting layout is a validation error
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
		const auto out = readImage(registry, ImportMap {}, "sceneColor", bytes, 2uL);
		ASSERT_NE(out, nullptr);

		const auto words = out->words();
		EXPECT_EQ(words[0], 0x34003800uL);
		EXPECT_EQ(words[1], 0x3C003A00uL);
		EXPECT_TRUE(validation().messages().empty());
	}

	namespace {
		constexpr auto presentFormat = vk::Format::eB8G8R8A8Unorm;

		/** Copies the imported `target` into the imported buffer `sceneReadback` after the present pass wrote it. */
		class TargetReadbackBlock final :
			public EffectBlock {
		public:
			explicit TargetReadbackBlock(const u64 bytes_) :
				bytes(bytes_) {}

		public:
			u64 bytes;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "target-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("targetReadback"));
				const auto target = builder_.import(
					"target",
					ImageDesc {
						.format = presentFormat,
						.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
						.layers = 1uL,
						.mips = 1uL,
						.samples = vk::SampleCountFlagBits::e1,
						.clear = None,
						.cube = false
					},
					RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
				);
				const SizeRule fixed {
					.mode = SizeRule::Mode::eFixed, .bytes = bytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				};
				const auto out = builder_.import(
					"sceneReadback", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
				);
				builder_.pass("targetReadback", [target, out] { return makeBody<ImageCopyBody>(target, out, sceneSide, sceneSide); })
				        .kind(PassKind::eTransfer)
				        .reads(target, Access::eTransferSrc)
				        .writes(out, Access::eTransferDst);
				builder_.slot(slot("present")).contributes(out);
			}
		};
	}

	TEST_F(SceneGpu, EndBlitsIntoTarget) {
		ASSERT_TRUE(registry.add(make_uptr<ClearSceneColorBlock>(std::array { 0.5F, 0.25F, 0.F, 1.F })).has_value());
		ASSERT_TRUE(
			registry.add(make_uptr<EndBlock>(sceneColorFormat, PresentTarget { presentFormat, vk::ImageLayout::eShaderReadOnlyOptimal })).has_value()
		);
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 4uLL;
		ASSERT_TRUE(registry.add(make_uptr<TargetReadbackBlock>(bytes)).has_value());
		features.push_back(feature("sceneClear"));
		features.push_back(feature("present"));
		features.push_back(feature("targetReadback"));

		FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, presentFormat, sceneSide };
		auto out = HostBuffer { device(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		ImportMap imports {};
		imports.emplace("target", ImportedResource { target.resource, 1uLL });
		imports["target"].resource.views = target.views.get();
		imports.emplace("sceneReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out.buffer.buffer }, .size = bytes }, 1uLL });
		ASSERT_TRUE(render(registry, imports, 2uL));

		// B8G8R8A8: byte 0 is blue
		const auto texel = out.words()[0];
		EXPECT_EQ(texel & 0xFFuL, 0uL);
		EXPECT_NEAR(static_cast<int>((texel >> 8) & 0xFFuL), 64, 1);
		EXPECT_NEAR(static_cast<int>((texel >> 16) & 0xFFuL), 128, 1);
		EXPECT_EQ((texel >> 24) & 0xFFuL, 0xFFuL);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, EndKeepsSceneWritersFromPruning) {
		ASSERT_TRUE(registry.add(make_uptr<ClearSceneColorBlock>()).has_value());
		ASSERT_TRUE(registry.add(make_uptr<EndBlock>(sceneColorFormat)).has_value());
		features.push_back(feature("sceneClear"));
		features.push_back(feature("present"));

		// no readback block: only the end block's `present` contribution keeps `sceneClearColor` alive
		GraphRenderer renderer { makeSceneShape(), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ASSERT_TRUE(pump(renderer, 0uLL, ImportMap {}));
		device()->vkDevice().waitIdle();
		EXPECT_GT(renderer.persistentWritten(), 0uLL);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, SceneShapeRendersAllBlocks) {
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, math::fvec3 { 0.F, 0.F, 1.F } };
		mustAdd(scene.registry, make_uptr<EndBlock>(sceneColorFormat));
		features = scene.features;
		features.push_back(feature("present"));

		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
		const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
		ASSERT_NE(out, nullptr);

		// every frame rendered with no pass skipped (`pump`), so depth, sky, shadow and material recorded each frame; the IBL passes only once
		for (auto i = 0uz; i < scene.iblRecords.size(); ++i) {
			EXPECT_EQ(scene.iblRecords[i].load(), 1uL) << "ibl pass " << i;
		}

		const auto sky = skyOf(1.F);
		const auto centre = centreOf(*out);
		EXPECT_GT(std::abs(centre[0] - sky) + std::abs(centre[1] - sky) + std::abs(centre[2] - sky), 1e-2F);
		EXPECT_GT(centre[0] + centre[1] + centre[2], 1e-2F);

		const auto texels = reinterpret_cast<const u16*>(out->words().data());
		for (auto c = 0uz; c < 3uz; ++c) {
			EXPECT_NEAR(halfToFloat(texels[c]), sky, 1e-2F) << "corner channel " << c;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, SkyShapeChangeRecompiles) {
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, FixedCamera {}.light };
		const auto format = vk::Format::eR16G16B16A16Sfloat;
		SkyCube small { device(), { 1.F, 1.F, 1.F, 1.F }, false, SkyShape { format, 64uL, 1uL } };
		SkyCube large { device(), { 1.F, 1.F, 1.F, 1.F }, false, SkyShape { format, 128uL, 1uL } };
		features = scene.features;

		GraphRenderer renderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		const auto swap = [&](ref<SkyCube> sky_, const u64 identity_) {
			scene.skyShape = sky_.shape;
			scene.imports.insert_or_assign("skyEnvironment", ImportedResource { sky_.resource, identity_ });
			return Settings { .hash = sky_.shape.edge };
		};

		const auto first = swap(small, contentSerial());
		ASSERT_TRUE(pump(renderer, 0uLL, scene.imports, first));
		const auto before = renderer.compiles();

		const auto second = swap(large, contentSerial());
		EXPECT_NE(second.hash, first.hash);
		for (auto frame = 1uLL; frame < 4uLL; ++frame) {
			ASSERT_TRUE(pump(renderer, frame, scene.imports, second));
		}

		device()->vkDevice().waitIdle();

		EXPECT_EQ(renderer.compiles(), before + 1uLL);
		EXPECT_EQ(cache->counters().failures, 0uLL);
		EXPECT_TRUE(validation().messages().empty());
	}

	// Regression: block order was ranked from the declaration probed at registration, so a sky set later ranked last and failed the recompile.
	TEST_F(SceneGpu, SkyAfterRegistrationRecompiles) {
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, FixedCamera {}.light, { .8F, .8F, .8F, 1.F }, false };
		features = scene.features;

		GraphRenderer renderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ASSERT_TRUE(pump(renderer, 0uLL, scene.imports, Settings { .hash = 0uLL }));
		const auto before = renderer.compiles();

		scene.skyShape = scene.sky.shape;
		scene.imports.insert_or_assign("skyEnvironment", ImportedResource { scene.sky.resource, contentSerial() });
		const auto withSky = Settings { .hash = scene.sky.shape.edge };
		for (auto frame = 1uLL; frame < 4uLL; ++frame) {
			ASSERT_TRUE(pump(renderer, frame, scene.imports, withSky));
		}

		device()->vkDevice().waitIdle();

		EXPECT_EQ(renderer.compiles(), before + 1uLL);
		EXPECT_EQ(cache->counters().failures, 0uLL);
		EXPECT_TRUE(validation().messages().empty());
	}

	// The headless harness has no render scene system, so the frame a scene view yields is faked from the harness cube and camera.
	TEST_F(SceneGpu, SceneViewSourceMatchesHandFilled) {
		const ShaderReader reader { readShader };
		const FixedCamera camera {};
		const UnitCube cube { device() };
		const auto effect = makeBrdfMaterialEffect(reader);
		ASSERT_NE(effect, nullptr);

		SceneViewFrame frame {};
		frame.inputs.view = camera.view;
		frame.inputs.projection = camera.projection;
		frame.inputs.lightDirection = camera.light;
		frame.inputs.draws.push_back(SceneDraw { &cube.vertexView, &cube.indexView, 36uL, 0uL, effect });
		frame.inputs.instanceCount = 1uL;
		frame.imports.emplace("sceneInstances", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { cube.instances.buffer.buffer }, .size = 64uLL }, 1uLL });
		frame.sky = SkyShape { vk::Format::eR16G16B16A16Sfloat, 64uL, 1uL };

		SceneViewSource source {};
		ImportMap imports {};
		Settings settings {};
		source.fill(targetKey, std::move(frame), imports, settings);

		const auto& inputs = *source.inputs();
		ASSERT_EQ(inputs.draws.size(), 1uz);
		EXPECT_EQ(inputs.draws.front().indexCount, 36uL);
		EXPECT_EQ(inputs.instanceCount, 1uL);
		EXPECT_EQ(std::memcmp(&inputs.view, &camera.view, sizeof(math::mat4)), 0);
		EXPECT_EQ(std::memcmp(&inputs.projection, &camera.projection, sizeof(math::mat4)), 0);
		EXPECT_TRUE(imports.contains("sceneInstances"));
		EXPECT_EQ(source.skyShape()->edge, 64uL);

		const auto first = settings.hash;
		source.fill(targetKey, SceneViewFrame { .sky = SkyShape { vk::Format::eR16G16B16A16Sfloat, 128uL, 1uL } }, imports, settings);
		EXPECT_NE(settings.hash, first);

		// the registry-reading fill over a view without a render scene system: the camera only, no sky inherited from earlier fills
		graphics::scene::SceneView view { nullptr, nullptr };
		view.updateProjection(camera.projection);
		view.updateView(math::Location { 0.F, 0.F, -1.3F }, math::Rotator {});
		source.fill(targetKey, view, imports, settings);
		EXPECT_TRUE(source.inputs()->draws.empty());
		EXPECT_EQ(source.inputs()->instanceCount, 0uL);
		EXPECT_EQ(std::memcmp(&source.inputs()->view, &view.getViewMatrix(), sizeof(math::mat4)), 0);
		EXPECT_EQ(std::memcmp(&source.inputs()->projection, &view.getProjectionMatrix(), sizeof(math::mat4)), 0);
		EXPECT_EQ(source.skyShape()->edge, 0uL);
	}

	TEST_F(SceneGpu, SceneViewSourceDropsVanishedImports) {
		SceneViewSource source {};
		ImportMap imports {};
		Settings settings {};
		imports.emplace("target", ImportedResource { DeviceResource {}, contentSerial() });

		SceneViewFrame sky {};
		sky.imports.emplace("skyEnvironment", ImportedResource { DeviceResource {}, contentSerial() });
		source.fill(targetKey, std::move(sky), imports, settings);
		ASSERT_TRUE(imports.contains("skyEnvironment"));

		source.fill(targetKey, SceneViewFrame {}, imports, settings);
		EXPECT_FALSE(imports.contains("skyEnvironment"));
		// what the source never imported stays
		EXPECT_TRUE(imports.contains("target"));
	}

	TEST_F(SceneGpu, SceneViewSourcePrunesPerTarget) {
		const auto otherKey = engine::render::generate_render_target_key();
		SceneViewSource source {};
		ImportMap withSky {};
		ImportMap withoutSky {};
		Settings settings {};

		SceneViewFrame sky {};
		sky.imports.emplace("skyEnvironment", ImportedResource { DeviceResource {}, contentSerial() });
		source.fill(targetKey, std::move(sky), withSky, settings);
		source.fill(otherKey, SceneViewFrame {}, withoutSky, settings);
		ASSERT_TRUE(withSky.contains("skyEnvironment"));

		// the other target's fill must not reset what this target imported
		source.fill(targetKey, SceneViewFrame {}, withSky, settings);
		EXPECT_FALSE(withSky.contains("skyEnvironment"));

		// a released target starts over: nothing of its last fill is pruned
		SceneViewFrame again {};
		again.imports.emplace("skyEnvironment", ImportedResource { DeviceResource {}, contentSerial() });
		source.fill(targetKey, std::move(again), withSky, settings);
		source.release(targetKey);
		source.fill(targetKey, SceneViewFrame {}, withSky, settings);
		EXPECT_TRUE(withSky.contains("skyEnvironment"));
	}

	// No skybox model: a headless registry cannot hold one, so the source is filled from the material scene instead.
	TEST_F(SceneGpu, SceneViewRendererSpecCompiles) {
		const ShaderReader reader { readShader };
		MaterialScene scene { device(), reader, FixedCamera {}.light };
		FlatImage target { device(), { 0.F, 0.F, 0.F, 0.F }, presentFormat, sceneSide };
		const auto filled = make_sptr<SceneViewSource>();
		ImportMap imports {};
		Settings settings {};
		filled->fill(targetKey, SceneViewFrame { .inputs = scene.inputs, .imports = scene.imports, .sky = scene.skyShape, .textures = scene.textures }, imports, settings);
		imports.emplace("target", ImportedResource { target.resource, contentSerial() });
		imports["target"].resource.views = target.views.get();

		auto spec = makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, sptr<SceneViewSource> { filled });
		ASSERT_NO_THROW(spec.blocks(registry));
		features = spec.features;

		GraphRenderer renderer { std::move(spec.shape), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		ASSERT_TRUE(pump(renderer, 0uLL, imports, settings));
		device()->vkDevice().waitIdle();

		EXPECT_EQ(renderer.compiles(), 1uLL);
		EXPECT_EQ(cache->counters().failures, 0uLL);
		EXPECT_TRUE(validation().messages().empty());
	}

	// The driver builds the blocks (and BlockRegistry probes each declare) before any fill, so an unfilled source must not throw.
	TEST_F(SceneGpu, SceneViewRendererSpecBuildsOnUnfilledSource) {
		const ShaderReader reader { readShader };
		auto spec = makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, make_sptr<SceneViewSource>());
		EXPECT_NO_THROW(spec.blocks(registry));
	}

	TEST_F(SceneGpu, MovedInstanceRendersAtNewTransform) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		const auto centreWith = [&](const std::optional<math::mat4> model_) {
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
			features = scene.features;
			auto pool = InstancePool { device() };
			pool.setup(8uL);
			if (model_) {
				pool.write(0uL, *model_);
				bindPool(scene, pool);
			}
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			pool.destroy();
			return out != nullptr ? centreOf(*out) : std::array<float, 3> { -1.F, -1.F, -1.F };
		};

		const auto baseline = centreWith(std::nullopt);
		const auto identity = centreWith(math::mat4 { 1.F });
		const auto moved = centreWith(movedBy(10.F));

		// the uploaded identity lands where the host-filled one renders; the moved one leaves the centre
		EXPECT_LT(centreDelta(identity, baseline), 1e-3F);
		EXPECT_GT(centreDelta(moved, baseline), 1e-2F);
		EXPECT_TRUE(validation().messages().empty());
	}

	// A range update of an instance that was uploaded before: same buffer, no grow, only the changed range travels.
	TEST_F(SceneGpu, RewrittenInstanceRendersAtNewTransform) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
		features = scene.features;
		auto pool = InstancePool { device() };
		pool.setup(8uL);
		pool.write(0uL, math::mat4 { 1.F });

		bindPool(scene, pool);
		const auto buffer = scene.imports["sceneInstances"].resource.buffer;
		const auto first = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
		ASSERT_NE(first, nullptr);

		const auto before = centreOf(*first);

		// a registry renders once, so the second frame is a new scene over the same pool buffer
		auto next = MaterialScene { device(), reader, FixedCamera {}.light };
		features = next.features;
		pool.write(0uL, movedBy(10.F));
		bindPool(next, pool);
		ASSERT_EQ(next.inputs.instanceUploads.regions.size(), 1uz);
		EXPECT_EQ(next.imports["sceneInstances"].resource.buffer, buffer);
		const auto second = readImage(next.registry, next.imports, "sceneColor", bytes, 3uL);
		ASSERT_NE(second, nullptr);

		const auto after = centreOf(*second);
		pool.destroy();

		EXPECT_GT(centreDelta(after, before), 1e-2F);
		EXPECT_TRUE(validation().messages().empty());
	}

	// A light written by a light model reaches the GPU: the pool's light replaces the host-filled one.
	TEST_F(SceneGpu, WrittenLightReachesTheGpu) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		const auto centreWith = [&](const bool pooled_) {
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
			features = scene.features;
			auto pool = graphics::SparseInstancePooled<graphics::GlslLight> { device() };
			pool.setup(sceneLightCapacity);
			if (pooled_) {
				auto light = graphics::GlslLight {};
				light.luminance = math::fvec4 { 0.F, 0.F, 0.F, 1.F };
				light.direction = math::fvec4 { FixedCamera {}.light.x, FixedCamera {}.light.y, FixedCamera {}.light.z, 0.F };
				light.limit = 0.F;
				pool.write(0uL, light);
				auto uploads = pool.takeUploads();
				scene.imports["sceneLights"] = ImportedResource {
					DeviceResource {
						.image = vk::Image {},
						.buffer = uploads.target,
						.size = static_cast<u64>(sceneLightCapacity) * sizeof(graphics::GlslLight)
					},
					uploads.generation
				};
				scene.inputs.lightUploads = std::move(uploads);
			}
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			pool.destroy();
			return out != nullptr ? centreOf(*out) : std::array<float, 3> { -1.F, -1.F, -1.F };
		};

		const auto lit = centreWith(false);
		const auto dark = centreWith(true);
		EXPECT_GT(centreDelta(dark, lit), 1e-2F);
		EXPECT_LT(dark[0] + dark[1] + dark[2], lit[0] + lit[1] + lit[2]);
		EXPECT_TRUE(validation().messages().empty());
	}

	// The pool grows between two renders; the new buffer carries every instance (a grow under a frame in flight is covered by the retire
	// tests).
	TEST_F(SceneGpu, GrowBetweenFramesKeepsInstances) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;
		const auto centreOfPool = [&](ref<InstancePool> pool_) {
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
			features = scene.features;
			bindPool(scene, pool_);
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			return out != nullptr ? centreOf(*out) : std::array<float, 3> { -1.F, -1.F, -1.F };
		};

		auto pool = InstancePool { device() };
		pool.setup(2uL);
		pool.write(0uL, movedBy(10.F));
		const auto before = centreOfPool(pool);

		// a duplicate at the same transform leaves the centre alone but forces a reallocation
		pool.acquire(64uL);
		pool.write(64uL, movedBy(10.F));
		const auto after = centreOfPool(pool);
		pool.destroy();

		EXPECT_LT(centreDelta(after, before), 1e-3F);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(SceneGpu, SecondTargetSeesUploadOfFirst) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		const auto centreWith = [&](const std::optional<math::mat4> model_) {
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
			features = scene.features;
			auto pool = InstancePool { device() };
			pool.setup(8uL);
			if (model_) {
				pool.write(0uL, *model_);
				bindPool(scene, pool);
			}
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			pool.destroy();
			return out != nullptr ? centreOf(*out) : std::array<float, 3> { -1.F, -1.F, -1.F };
		};
		const auto baseline = centreWith(std::nullopt);
		const auto expected = centreWith(movedBy(10.F));
		ASSERT_GT(centreDelta(expected, baseline), 1e-2F);

		auto pool = InstancePool { device() };
		pool.setup(8uL);
		pool.write(0uL, movedBy(10.F));

		for (auto target = 0uz; target < 2uz; ++target) {
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
			features = scene.features;
			bindPool(scene, pool);
			// the first target took the batch; the second one's is empty and still sees the instance
			EXPECT_EQ(scene.inputs.instanceUploads.regions.empty(), target != 0uz);
			const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
			ASSERT_NE(out, nullptr) << "target " << target;
			EXPECT_LT(centreDelta(centreOf(*out), expected), 1e-3F) << "target " << target;
		}
		pool.destroy();
		EXPECT_TRUE(validation().messages().empty());
	}

	// The driver gives the batch back when the inputs callback throws, and the next frame uploads it.
	TEST_F(SceneGpu, FailureAfterRenderedFrameRequeuesNothing) {
		const auto reader = ShaderReader { readShader };

		auto pool = InstancePool { device() };
		pool.setup(8uL);
		pool.write(0uL, movedBy(10.F));

		const auto filled = make_sptr<SceneViewSource>();
		auto imports = ImportMap {};
		auto settings = Settings {};
		auto frame = SceneViewFrame {};
		frame.inputs.instanceUploads = pool.takeUploads();
		frame.instancePool = std::addressof(pool);
		filled->fill(targetKey, std::move(frame), imports, settings);

		auto spec = makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, sptr<SceneViewSource> { filled });
		ASSERT_TRUE(static_cast<bool>(spec.rendered));

		// the frame rendered, then a later frame fails before its inputs ran: the settled batch must not come back
		spec.rendered(targetKey, FrameResult {});
		spec.failed(targetKey);
		EXPECT_TRUE(pool.takeUploads().regions.empty());
		pool.destroy();
	}

	TEST_F(SceneGpu, DriverFailureRequeuesInstanceUploads) {
		const auto reader = ShaderReader { readShader };
		const auto bytes = static_cast<u64>(sceneSide) * sceneSide * 8uLL;

		auto pool = InstancePool { device() };
		pool.setup(8uL);
		pool.write(0uL, movedBy(10.F));

		const auto filled = make_sptr<SceneViewSource>();
		auto imports = ImportMap {};
		auto settings = Settings {};
		auto frame = SceneViewFrame {};
		frame.inputs.instanceUploads = pool.takeUploads();
		frame.instancePool = std::addressof(pool);
		filled->fill(targetKey, std::move(frame), imports, settings);
		EXPECT_TRUE(pool.takeUploads().regions.empty());

		auto spec = makeSceneViewRendererSpec("Editor-Viewport-Renderer", reader, sptr<SceneViewSource> { filled });
		ASSERT_TRUE(static_cast<bool>(spec.failed));
		ASSERT_NO_THROW(spec.blocks(registry));

		features = spec.features;

		auto renderer = GraphRenderer { std::move(spec.shape), registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
		u32 hooks = 0uL;
		auto driver = GraphFrameDriver {
			device(), renderer, features, Settings {},
			[](ref<render::FrameRequest>, ref<ImportMap>, ref<Settings>, ref<FrameSync>) { throw std::runtime_error("inputs failed"); },
			{},
			[&](const engine::render::RenderTargetKey key_) {
				++hooks;
				spec.failed(key_);
			}
		};
		auto request = render::FrameRequest { .targetKey = targetKey };
		EXPECT_THROW((void)driver.frame(request), std::runtime_error);
		EXPECT_EQ(hooks, 1uL);

		// the batch is back: the next frame takes it and shows the new transform
		auto scene = MaterialScene { device(), reader, FixedCamera {}.light };
		features = scene.features;
		bindPool(scene, pool);
		ASSERT_EQ(scene.inputs.instanceUploads.regions.size(), 1uz);
		EXPECT_EQ(scene.inputs.instanceUploads.regions.front().dstOffset, 0uLL);
		const auto out = readImage(scene.registry, scene.imports, "sceneColor", bytes, 3uL);
		ASSERT_NE(out, nullptr);

		auto baselineScene = MaterialScene { device(), reader, FixedCamera {}.light };
		features = baselineScene.features;
		const auto base = readImage(baselineScene.registry, baselineScene.imports, "sceneColor", bytes, 3uL);
		ASSERT_NE(base, nullptr);
		EXPECT_GT(centreDelta(centreOf(*out), centreOf(*base)), 1e-2F);
		pool.destroy();
		EXPECT_TRUE(validation().messages().empty());
	}

	/**/

	namespace {

		/** Points the scene's instances at the pool's buffer and hands it the pool's pending batch, as SceneViewSource::fill does. */
		void bindPool(ref<MaterialScene> scene_, ref<InstancePool> pool_) {
			auto uploads = pool_.takeUploads();
			scene_.imports["sceneInstances"] = ImportedResource {
				DeviceResource { .image = vk::Image {}, .buffer = uploads.target, .size = pool_.getPoolView()->size() }, uploads.generation
			};
			scene_.inputs.instanceUploads = std::move(uploads);
		}

		float centreDelta(const std::array<float, 3>& a_, const std::array<float, 3>& b_) {
			return std::abs(a_[0] - b_[0]) + std::abs(a_[1] - b_[1]) + std::abs(a_[2] - b_[2]);
		}

		math::mat4 movedBy(const float x_) {
			auto model = math::mat4 { 1.F };
			auto words = std::array<float, 16> {};
			std::memcpy(words.data(), &model, sizeof(model));
			words[12] = x_;
			std::memcpy(&model, words.data(), sizeof(model));
			return model;
		}
	}
}
