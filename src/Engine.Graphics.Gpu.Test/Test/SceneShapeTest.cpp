#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/SkyCube.hpp"
#include "../Harness/FlatImage.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Render;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.Scene;
import Engine.Scheduler;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::render::graph;
using namespace hg::engine::accel;

namespace hg::test::gpu {
	namespace {
		class ImageCopyBody final :
			public PassBody {
		public:
			ImageCopyBody(const ResourceHandle image_, const ResourceHandle out_, const u32 width_, const u32 height_) :
				image(image_),
				out(out_),
				width(width_),
				height(height_) {}

		public:
			ResourceHandle image;
			ResourceHandle out;

			u32 width;
			u32 height;

		public:
			void record(ref<PassContext> context_) override {
				context_.commands().copy(whole(image), out, width, height, 1u);
			}
		};

		constexpr auto sceneColorFormat = vk::Format::eR16G16B16A16Sfloat;
		constexpr u32 sceneSide = 64uL;

		/** Clears `sceneColor` to RGBA16F (0.5, 0.25, 0.75, 1.0), the way a scene pass writes its target. */
		class ClearColorBody final :
			public PassBody {
		public:
			explicit ClearColorBody(const ResourceHandle image_) :
				image(image_) {}

		public:
			ResourceHandle image;

		public:
			void record(ref<PassContext> context_) override {
				render::cmd::RenderingInfo info {};
				info.colors.push_back(
					render::cmd::RenderingAttachment {
						whole(image),
						vk::ImageLayout::eColorAttachmentOptimal,
						vk::AttachmentLoadOp::eClear,
						vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearColorValue { std::array { 0.5F, 0.25F, 0.75F, 1.F } } }
					}
				);
				info.area = vk::Rect2D { { 0L, 0L }, { sceneSide, sceneSide } };
				context_.beginRendering(std::move(info));
				context_.commands().endRendering();
			}
		};

		/** Declares the scene targets like a scene block and writes a known clear into `sceneColor`. */
		class ClearSceneColorBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene-clear-color";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneClear"));
				const auto targets = declareSceneTargets(builder_, sceneColorFormat);
				const auto color = targets.color;
				builder_.pass("sceneClearColor", [color] { return makeBody<ClearColorBody>(color); })
				        .kind(PassKind::eGraphics)
				        .writes(color, Access::eColorWrite);
				builder_.slot(slot("lighting")).contributes(color);
			}
		};

		/** Declares the scene targets like every scene block and copies one of them into the imported buffer `sceneReadback`. */
		class SceneReadbackBlock final :
			public EffectBlock {
		public:
			SceneReadbackBlock(const bool depth_, const u32 width_, const u32 height_, const u64 bytes_) :
				depth(depth_),
				width(width_),
				height(height_),
				bytes(bytes_) {}

		public:
			bool depth;

			u32 width;
			u32 height;
			u64 bytes;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene-readback";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneReadback"));
				const auto targets = declareSceneTargets(builder_, sceneColorFormat);
				const auto image = depth ? targets.depth : targets.color;

				const SizeRule fixed {
					.mode = SizeRule::Mode::eFixed, .bytes = bytes, .stride = 0uLL, .countName = {}, .capacity = 0uLL, .growth = 1.F
				};
				const auto out = builder_.import(
					"sceneReadback", BufferDesc { .size = fixed }, RestingState { vk::ImageLayout::eUndefined, Access::eTransferDst }
				);
				builder_.pass("sceneReadback", [image, out, w = width, h = height] { return makeBody<ImageCopyBody>(image, out, w, h); })
				        .kind(PassKind::eTransfer)
				        .reads(image, Access::eTransferSrc)
				        .writes(out, Access::eTransferDst);
				builder_.slot(slot("present")).contributes(out);
			}
		};

		/** A unit cube (8 corners, 36 indices) and one identity instance in host visible buffers. */
		struct UnitCube {
			UnitCube(ref<const sptr<graphics::Device>> device_) :
				vertices(device_, 8uLL * sizeof(graphics::vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
				indices(device_, 36uLL * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT),
				instances(device_, 16uLL * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
				// the pipeline fetches with the engine's vertex stride (StageIr.cpp), not the view's
				std::array<graphics::vertex, 8> corners {};
				for (auto i = 0uz; i < corners.size(); ++i) {
					corners[i].position = math::vec3 {
						(i & 1uz) != 0uz ? 0.5F : -0.5F, (i & 2uz) != 0uz ? 0.5F : -0.5F, (i & 4uz) != 0uz ? 0.5F : -0.5F
					};
					corners[i].uvm = math::vec3 { corners[i].position.x + .5F, corners[i].position.y + .5F, 0.F };
					corners[i].normal = math::vec3 { corners[i].position.x, corners[i].position.y, corners[i].position.z }.normalized();
				}

				std::memcpy(vertices.words().data(), corners.data(), sizeof(corners));

				constexpr std::array<u32, 36> order {
					0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5
				};
				std::ranges::copy(order, indices.words().begin());

				const auto model = instances.words();
				for (auto i = 0uz; i < 16uz; ++i) {
					model[i] = std::bit_cast<u32>((i % 5uz) == 0uz ? 1.F : 0.F);
				}
			}

			HostBuffer vertices;
			HostBuffer indices;
			HostBuffer instances;

			graphics::VertexBufferView vertexView {
				.stride = sizeof(graphics::vertex), .size = 8z * static_cast<s64>(sizeof(graphics::vertex)), .offset = 0z, .buffer = vertices.buffer.buffer
			};
			graphics::IndexBufferView indexView {
				.vertexIndexType = graphics::VertexIndexType::eU32, .size = 36z * sizeof(u32), .offset = 0z, .buffer = indices.buffer.buffer
			};
		};
	}

	class SceneGpu :
		public ExecutorGpu {
	protected:
		BlockRegistry registry {};
		VkPipelineBackend backend {};
		ArtifactStore artifacts {};
		uptr<PipelineCache> cache {};
		uptr<CachedPipelineSource> source {};
		/** The enabled features: a block only declares when one it provides is enabled. */
		FeatureSet features {};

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

		/** Renders `frames_` frames of the scene shape; false when one did not finish or a pipeline failed. */
		bool render(ref<BlockRegistry> registry_, ref<const ImportMap> imports_, const u32 frames_) {
			GraphRenderer renderer { makeSceneShape(), registry_, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			for (auto frame = 0uL; frame < frames_; ++frame) {
				if (not pump(renderer, frame, imports_)) {
					return false;
				}
			}

			device()->vkDevice().waitIdle();
			return true;
		}

		/**
		 * Adds `SceneReadbackBlock` to the caller's registry and imports, renders `frames_` frames in one renderer and returns
		 * the host buffer holding `sceneColor` or `sceneDepth` (`name_`); null when a frame failed.
		 */
		uptr<HostBuffer> readImage(ref<BlockRegistry> registry_, ImportMap imports_, const StringView name_, const u64 bytes_, const u32 frames_) {
			if (not registry_.add(make_uptr<SceneReadbackBlock>(name_ == "sceneDepth", sceneSide, sceneSide, bytes_)).has_value()) {
				return {};
			}

			features.push_back(feature("sceneReadback"));
			auto out = make_uptr<HostBuffer>(device(), bytes_, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
			imports_.emplace("sceneReadback", ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { out->buffer.buffer }, .size = bytes_ }, 1uLL });
			if (not render(registry_, imports_, frames_)) {
				return {};
			}

			return out;
		}

		bool pump(ref<GraphRenderer> renderer_, const u64 frame_, ref<const ImportMap> imports_) {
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

	TEST_F(SceneGpu, EmptySceneShapeCompiles) {
		const UnitCube cube { device() };
		ImportMap imports {};
		ASSERT_TRUE(render(registry, imports, 1uL));
		EXPECT_TRUE(validation().messages().empty());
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

		/** CPU mirror of `sky.fs.asl`: tonemapAces, then gamma 1/2.2. */
		[[nodiscard]] float skyOf(const float src_) {
			const auto aces = std::clamp((src_ * (2.51F * src_ + 0.03F)) / (src_ * (2.43F * src_ + 0.59F) + 0.14F), 0.F, 1.F);
			return std::pow(aces, 1.F / 2.2F);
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
		/** Fixed camera 1.3 in front of the origin looking +Z, and a light tilted off every axis. */
		struct FixedCamera {
			FixedCamera() {
				view = math::mat4::make_identity();
				view[3][2] = 1.3F;

				graphics::scene::SceneViewEye eye {};
				eye.updateProjection(math::perspective(math::pih_f, 1.F, .1F, 512.F));
				projection = eye.getProjectionMatrix();
			}

			math::mat4 view;
			math::mat4 projection;
			math::fvec3 light = math::fvec3 { 0.3F, -1.F, 0.2F }.normalized();
		};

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
		const ShaderReader reader { readShader };
		const auto effect = makeDirectionalShadowEffect(reader);
		ASSERT_NE(effect, nullptr);

		const FixedCamera camera {};
		const UnitCube cube { device() };
		SceneInputs inputs {};
		inputs.view = camera.view;
		inputs.projection = camera.projection;
		inputs.lightDirection = camera.light;
		inputs.draws.push_back(SceneDraw { &cube.vertexView, &cube.indexView, 36uL, 0uL, nullptr });
		inputs.instanceCount = 1uL;

		const auto cascades = graphics::computeDirectionalCascades(camera.view, camera.projection, camera.light);
		HostBuffer shadows { device(), sizeof(graphics::GlslDirectionalShadow), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
		std::memcpy(shadows.words().data(), &cascades, sizeof(cascades));

		ImportMap imports {};
		imports.emplace(
			"sceneShadows",
			ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { shadows.buffer.buffer }, .size = sizeof(cascades) }, 1uLL }
		);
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
			const auto x = std::clamp(static_cast<u32>((clip.x / clip.w * .5F + .5F) * directionalShadowEdge), u32 { 0 }, static_cast<u32>(directionalShadowEdge - 1uL));
			const auto y = std::clamp(static_cast<u32>((clip.y / clip.w * .5F + .5F) * directionalShadowEdge), u32 { 0 }, static_cast<u32>(directionalShadowEdge - 1uL));

			const auto words = out->words();
			EXPECT_LT(std::bit_cast<float>(words[static_cast<size_t>(y) * directionalShadowEdge + x]), 1.F) << "layer " << layer;
			EXPECT_EQ(words[0], std::bit_cast<u32>(1.F)) << "layer " << layer;
		}

		EXPECT_TRUE(validation().messages().empty());
	}

	namespace {
		void mustAdd(ref<BlockRegistry> registry_, uptr<EffectBlock> block_) {
			if (not registry_.add(std::move(block_)).has_value()) {
				throw std::runtime_error("MaterialScene: block registration failed.");
			}
		}

		/** The cube lit by one directional light under a constant white sky, every block of the forward material path registered. */
		struct MaterialScene {
			MaterialScene(ref<const sptr<graphics::Device>> device_, ref<const ShaderReader> reader_, const math::fvec3 light_, const std::array<float, 4> albedo_ = { .8F, .8F, .8F, 1.F }) :
				cube(device_),
				sky(device_, { 1.F, 1.F, 1.F, 1.F }),
				albedo(device_, albedo_),
				normal(device_, { .5F, .5F, 1.F, 1.F }),
				arm(device_, { 1.F, .5F, 0.F, 1.F }),
				lights(device_, sceneLightCapacity * sizeof(graphics::GlslLight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT),
				lightInfo(device_, 16uLL, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT),
				shadows(device_, sizeof(graphics::GlslDirectionalShadow), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
				const FixedCamera camera {};
				effect = makeBrdfMaterialEffect(reader_);
				const auto shadowEffect = makeDirectionalShadowEffect(reader_);
				const auto skyEffect = makeSkyEffect(reader_);
				if (effect == nullptr || shadowEffect == nullptr || skyEffect == nullptr) {
					throw std::runtime_error("MaterialScene: an effect failed to build.");
				}

				inputs.view = camera.view;
				inputs.projection = camera.projection;
				inputs.lightDirection = light_;
				inputs.draws.push_back(SceneDraw { &cube.vertexView, &cube.indexView, 36uL, 0uL, effect });
				inputs.instanceCount = 1uL;

				graphics::GlslLight light {};
				light.luminance = math::fvec4 { 3.F, 3.F, 3.F, 1.F };
				light.direction = math::fvec4 { light_.x, light_.y, light_.z, 0.F };
				light.limit = 0.F;
				std::memcpy(lights.words().data(), &light, sizeof(light));
				lightInfo.words()[0] = 1uL;

				// shortcut: the test fills `sceneShadows` itself until host tasks execute (Task 17)
				const auto cascades = graphics::computeDirectionalCascades(camera.view, camera.projection, light_);
				std::memcpy(shadows.words().data(), &cascades, sizeof(cascades));

				const auto buffer = [](ref<const HostBuffer> host_, const u64 size_) {
					return ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { host_.buffer.buffer }, .size = size_ }, 1uLL };
				};
				imports.emplace("skyEnvironment", ImportedResource { sky.resource, 1uLL });
				imports.emplace("sceneShadows", buffer(shadows, sizeof(cascades)));
				imports.emplace("sceneInstances", buffer(cube.instances, 16uLL * sizeof(float)));
				imports.emplace("sceneLights", buffer(lights, sceneLightCapacity * sizeof(graphics::GlslLight)));
				imports.emplace("sceneLightInfo", buffer(lightInfo, 16uLL));

				const MaterialTextures textures { { albedo.view(), normal.view(), arm.view() } };
				mustAdd(registry, make_uptr<render::graph::DepthBlock>(sceneColorFormat));
				mustAdd(registry, make_uptr<SkyBlock>(skyEffect, sky.shape, &inputs, sceneColorFormat));
				mustAdd(registry, 
					make_uptr<BrdfIblBlock>(
						makeBrdfLutEffect(reader_), [this] { ++iblRecords[0]; }, makeBrdfPrefilterEffect(reader_), makeBrdfIrradianceEffect(reader_),
						[this] { ++iblRecords[1]; }, [this] { ++iblRecords[2]; }, sky.shape
					)
				);
				mustAdd(registry, make_uptr<DirectionalShadowBlock>(shadowEffect, &inputs));
				mustAdd(registry, make_uptr<ForwardMaterialBlock>(effect, &inputs, sceneColorFormat, textures));

				for (const auto name : { "sceneDepth"sv, "sceneSky"sv, "sceneView"sv, "sceneShadow"sv, "sceneMaterial"sv }) {
					features.push_back(feature(name));
				}
			}

			UnitCube cube;
			SkyCube sky;
			FlatImage albedo;
			FlatImage normal;
			FlatImage arm;
			HostBuffer lights;
			HostBuffer lightInfo;
			HostBuffer shadows;
			EffectRef effect;
			SceneInputs inputs {};
			/** Records of the lut, prefilter and irradiance passes. */
			std::array<std::atomic<u32>, 3> iblRecords {};
			BlockRegistry registry {};
			ImportMap imports {};
			FeatureSet features {};
		};

		[[nodiscard]] std::array<float, 3> centreOf(ref<const HostBuffer> out_) {
			const auto texels = reinterpret_cast<const u16*>(out_.words().data());
			const auto at = (static_cast<size_t>(sceneSide / 2uL) * sceneSide + sceneSide / 2uL) * 4uz;
			return { halfToFloat(texels[at]), halfToFloat(texels[at + 1uz]), halfToFloat(texels[at + 2uz]) };
		}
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
					result = renderer.frame(FrameTarget { .key = 1uLL, .extent = extentOf(64uL), .slot = 0uL }, features, Settings {}, frame_, SwitchState {}, scene.imports);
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
}
