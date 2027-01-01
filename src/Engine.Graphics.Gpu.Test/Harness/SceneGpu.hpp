#pragma once

#include <Engine.Graphics/vkinc.hpp>

#include "ExecutorGpu.hpp"
#include "FlatImage.hpp"
#include "GpuTest.hpp"
#include "HostBuffer.hpp"
#include "IblHelpers.hpp"
#include "ReadbackProbe.hpp"
#include "SkyCube.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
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
#endif

/* shared by SceneShapeTest and GraphBenchTest; each includer gets its own copy */
namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using namespace hg::engine::accel;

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

		/** Clears `sceneColor` to RGBA16F `colour` (default (0.5, 0.25, 0.75, 1.0)), the way a scene pass writes its target. */
		class ClearColorBody final :
			public PassBody {
		public:
			ClearColorBody(const ResourceHandle image_, const ptr<const std::array<float, 4>> colour_) :
				image(image_),
				colour(colour_) {}

		public:
			ResourceHandle image;
			/** Read at record time, so a test can change it between frames. */
			ptr<const std::array<float, 4>> colour;

		public:
			void record(ref<PassContext> context_) override {
				const auto colors = std::array {
					render::cmd::RenderingAttachment {
						whole(image),
						vk::ImageLayout::eColorAttachmentOptimal,
						vk::AttachmentLoadOp::eClear,
						vk::AttachmentStoreOp::eStore,
						vk::ClearValue { vk::ClearColorValue { *colour } }
					}
				};
				context_.beginRendering(render::cmd::RenderingInfo {
					.colors = colors,
					.area = vk::Rect2D { { 0L, 0L }, { sceneSide, sceneSide } }
				});
				context_.commands().endRendering();
			}
		};

		/** Declares the scene targets like a scene block and writes a known clear into `sceneColor`. */
		class ClearSceneColorBlock final :
			public EffectBlock {
		public:
			explicit ClearSceneColorBlock(const std::array<float, 4> colour_ = { 0.5F, 0.25F, 0.75F, 1.F }) :
				colour(colour_) {}

		public:
			std::array<float, 4> colour;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene-clear-color";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneClear"));
				const auto targets = declareSceneTargets(builder_, sceneColorFormat);
				const auto color = targets.color;
				builder_.pass("sceneClearColor", [color, live = &colour] { return makeBody<ClearColorBody>(color, live); })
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

		/** Declares the scene targets like every scene block and reads `sceneColor` or `sceneDepth` back through the readback ring. */
		class SceneHostReadBlock final :
			public EffectBlock {
		public:
			explicit SceneHostReadBlock(const bool depth_) :
				depth(depth_) {}

		public:
			bool depth;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "scene-host-read";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("sceneReadback"));
				const auto targets = declareSceneTargets(builder_, sceneColorFormat);
				static_cast<void>(builder_.readback(depth ? targets.depth : targets.color));
			}
		};

		/** A unit cube (8 corners, 36 indices) and one identity instance in host visible buffers. */
		struct UnitCube {
			/** `padding_` extra bytes per vertex: the pipeline must fetch with the view's stride. */
			UnitCube(ref<const sptr<graphics::Device>> device_, const u64 padding_ = 0uLL) :
				stride(sizeof(graphics::vertex) + padding_),
				vertices(device_, 8uLL * stride, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT),
				indices(device_, 36uLL * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT),
				instances(device_, 16uLL * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
				std::array<graphics::vertex, 8> corners {};
				for (auto i = 0uz; i < corners.size(); ++i) {
					corners[i].position = math::vec3 {
						(i & 1uz) != 0uz ? 0.5F : -0.5F, (i & 2uz) != 0uz ? 0.5F : -0.5F, (i & 4uz) != 0uz ? 0.5F : -0.5F
					};
					corners[i].uvm = math::vec3 { corners[i].position.x + .5F, corners[i].position.y + .5F, 0.F };
					corners[i].normal = math::vec3 { corners[i].position.x, corners[i].position.y, corners[i].position.z }.normalized();
				}

				for (auto i = 0uz; i < corners.size(); ++i) {
					std::memcpy(reinterpret_cast<ptr<std::byte>>(vertices.words().data()) + i * stride, &corners[i], sizeof(graphics::vertex));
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

			u64 stride;
			HostBuffer vertices;
			HostBuffer indices;
			HostBuffer instances;

			graphics::VertexBufferView vertexView {
				.stride = static_cast<decltype(graphics::VertexBufferView::stride)>(stride), .size = 8z * static_cast<s64>(stride), .offset = 0z, .buffer = vertices.buffer.buffer
			};
			graphics::IndexBufferView indexView {
				.vertexIndexType = graphics::VertexIndexType::eU32, .size = 36z * sizeof(u32), .offset = 0z, .buffer = indices.buffer.buffer
			};
		};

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

		/** A fresh import identity per call: each harness resource is written once, so its content serial is fixed at creation. */
		[[nodiscard]] u64 contentSerial() {
			static std::atomic<u64> next { 1uLL };
			return next++;
		}

		void mustAdd(ref<BlockRegistry> registry_, uptr<EffectBlock> block_) {
			if (not registry_.add(std::move(block_)).has_value()) {
				throw std::runtime_error("MaterialScene: block registration failed.");
			}
		}

		/** The cube lit by one directional light under a constant white sky, every block of the forward material path registered. */
		struct MaterialScene {
			MaterialScene(ref<const sptr<graphics::Device>> device_, ref<const ShaderReader> reader_, const math::fvec3 light_, const std::array<float, 4> albedo_ = { .8F, .8F, .8F, 1.F }, const bool skyAtRegistration_ = true, uptr<EffectBlock> lightGrid_ = {}) :
				cube(device_),
				sky(device_, { 1.F, 1.F, 1.F, 1.F }),
				albedo(device_, albedo_),
				normal(device_, { .5F, .5F, 1.F, 1.F }),
				arm(device_, { 1.F, .5F, 0.F, 1.F }),
				lights(device_, sizeof(graphics::GlslLight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) {
				const FixedCamera camera {};
				// without, the blocks register with an empty sky and the caller sets shape and import later
				if (skyAtRegistration_) {
					skyShape = sky.shape;
				}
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

				const auto light = graphics::makeDirectionalLight({ 3.F, 3.F, 3.F }, light_);
				std::memcpy(lights.words().data(), &light, sizeof(light));
				inputs.lightInfo.lightCount = 1uL;

				inputs.sunShadow = graphics::computeDirectionalCascades(camera.view, camera.projection, light_);
				inputs.sunShadow.lightSlot = 0uL;

				const auto buffer = [](ref<const HostBuffer> host_, const u64 size_) {
					return ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { host_.buffer.buffer }, .size = size_ }, contentSerial() };
				};
				if (skyAtRegistration_) {
					imports.emplace("skyEnvironment", ImportedResource { sky.resource, contentSerial() });
				}
				imports.emplace("sceneInstances", buffer(cube.instances, 16uLL * sizeof(float)));
				imports.emplace("sceneLights", buffer(lights, sizeof(graphics::GlslLight)));

				textures = MaterialTextures { { albedo.view(), normal.view(), arm.view() } };
				mustAdd(registry, make_uptr<render::graph::DepthBlock>(sceneColorFormat));
				mustAdd(registry, make_uptr<SkyBlock>(skyEffect, &skyShape, &inputs, sceneColorFormat));
				mustAdd(
					registry,
					make_uptr<BrdfIblBlock>(
						makeBrdfLutEffect(reader_), [this] { ++iblRecords[0]; }, makeBrdfPrefilterEffect(reader_), makeBrdfIrradianceEffect(reader_),
						[this] { ++iblRecords[1]; }, [this] { ++iblRecords[2]; }, &skyShape
					)
				);
				mustAdd(registry, make_uptr<DirectionalShadowBlock>(shadowEffect, &inputs));
				if (lightGrid_ == nullptr) {
					lightGrid_ = make_uptr<LightGridBlock>(makeLightGridEffects(), &inputs, sceneColorFormat, LightGridConfig {});
				}
				mustAdd(registry, std::move(lightGrid_));
				mustAdd(registry, make_uptr<ForwardMaterialBlock>(effect, &inputs, sceneColorFormat, &textures, LightGridConfig {}));

				for (const auto name : { "sceneDepth"sv, "sceneSky"sv, "sceneView"sv, "sceneShadow"sv, "sceneLights"sv, "sceneMaterial"sv }) {
					features.push_back(feature(name));
				}
			}

			UnitCube cube;
			SkyCube sky;
			/** What the sky and IBL blocks declare `skyEnvironment` from; change it together with the import and recompile. */
			SkyShape skyShape {};
			FlatImage albedo;
			FlatImage normal;
			FlatImage arm;
			/** What ForwardMaterialBlock binds as mat-static-0..2. */
			MaterialTextures textures {};
			HostBuffer lights;
			EffectRef effect;
			SceneInputs inputs {};
			/** Records of the lut, prefilter and irradiance passes. */
			std::array<std::atomic<u32>, 3> iblRecords {};
			BlockRegistry registry {};
			ImportMap imports {};
			FeatureSet features {};
		};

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
			 * Adds `SceneHostReadBlock` to the caller's registry, renders frames in one renderer until `frames_` of them delivered and
			 * returns the bytes of `sceneColor` or `sceneDepth` (`name_`); null when the probe stopped early.
			 */
			uptr<ReadbackData> readImage(ref<BlockRegistry> registry_, ImportMap imports_, const StringView name_, const u64 bytes_, const u32 frames_) {
				if (not registry_.add(make_uptr<SceneHostReadBlock>(name_ == "sceneDepth")).has_value()) {
					return {};
				}

				features.push_back(feature("sceneReadback"));
				GraphRenderer renderer { makeSceneShape(), registry_, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
				auto out = probeReadback(renderer, name_, imports_, frames_);
				if (out != nullptr && out->data.size() * sizeof(u32) != bytes_) {
					ADD_FAILURE() << "readback size " << out->data.size() * sizeof(u32) << " != " << bytes_;
					return {};
				}

				return out;
			}

			/** Probes `name_` until `frames_` frames delivered it; null after an `ADD_FAILURE` when the probe stopped early. */
			uptr<ReadbackData> probeReadback(
				ref<GraphRenderer> renderer_,
				const StringView name_,
				ref<const ImportMap> imports_,
				const u32 frames_
			) {
				auto out = uptr<ReadbackData> {};
				awaitOnFiber(
					[&] {
						auto probe = ReadbackProbe { renderer_, cache.get(), name_ };
						const auto target = FrameTarget { .key = targetKey, .extent = extentOf(sceneSide), .slot = 0uL };
						const auto stop = probe.run(frames_, target, features, imports_);
						if (stop != ProbeStop::eDelivered) {
							ADD_FAILURE() << "readback probe stopped without data: " << static_cast<u32>(stop);
							return;
						}

						out = make_uptr<ReadbackData>(*probe.latest());
					}
				);
				return out;
			}

			bool pump(
				ref<GraphRenderer> renderer_,
				const u64 frame_,
				ref<const ImportMap> imports_,
				const Settings settings_ = Settings {},
				ref<const FrameSync> sync_ = noSync,
				const u32 slot_ = 0uL,
				const Opt<engine::render::RenderTargetKey> key_ = None
			) {
				const auto key = key_.has_value() ? *key_ : targetKey;
				const auto deadline = std::chrono::steady_clock::now() + testDeadline;
				// binary semaphores are consumed once per frame, as the driver does by clearing the request's waits
				auto first = true;
				while (std::chrono::steady_clock::now() < deadline) {
					const auto& sync = std::exchange(first, false) ? sync_ : noSync;
					// the fiber outlives a timed-out wait, so everything it touches is owned by shared state, not this frame
					struct Shared {
						std::atomic<u32> done { 0uL };
						FrameResult result {};
						ImportMap imports;
						Settings settings;
						FrameSync sync;
					};
					const auto shared = std::make_shared<Shared>();
					shared->imports = imports_;
					shared->settings = settings_;
					shared->sync = sync;
					device()->graphicsQueue()->extract();
					onFiber(
						[this, shared, &renderer_, frame_, slot_, key] {
							shared->result = renderer_.frame(
								FrameTarget { .key = key, .extent = extentOf(64uL), .slot = slot_ },
								features,
								shared->settings,
								frame_,
								SwitchState {},
								shared->imports,
								shared->sync
							);
							++shared->done;
						}
					);
					if (not eventually(shared->done, 1uL)) {
						return false;
					}

					const auto result = shared->result;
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
	}
}
