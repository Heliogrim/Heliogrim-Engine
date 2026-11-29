#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/GpuTest.hpp"
#include "../Harness/HostBuffer.hpp"
#include "../Harness/IblHelpers.hpp"
#include "../Harness/SkyCube.hpp"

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
				vertices(device_, 8uLL * 3uLL * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
				indices(device_, 36uLL * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT),
				instances(device_, 16uLL * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
				const auto corners = vertices.words();
				for (auto i = 0uz; i < 8uz; ++i) {
					corners[i * 3uz + 0uz] = std::bit_cast<u32>((i & 1uz) != 0uz ? 0.5F : -0.5F);
					corners[i * 3uz + 1uz] = std::bit_cast<u32>((i & 2uz) != 0uz ? 0.5F : -0.5F);
					corners[i * 3uz + 2uz] = std::bit_cast<u32>((i & 4uz) != 0uz ? 0.5F : -0.5F);
				}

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
				.stride = 3uz * sizeof(float), .size = 8z * 3z * sizeof(float), .offset = 0z, .buffer = vertices.buffer.buffer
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
}
