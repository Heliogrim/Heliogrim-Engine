#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/SceneGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.RenderGraph.Renderer;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace hg::test::gpu {
	namespace {
		using Lights = Vector<graphics::GlslLight>;

		constexpr auto gridExtent = math::uivec2 { 320, 200 };

		struct GridData {
			LightGridState state {};
			Vector<u32> list;
			Vector<u32> cells;
			Vector<u32> pool;
		};

		class LightGridReadBlock final :
			public EffectBlock {
		public:
			explicit LightGridReadBlock(const LightGridConfig config_) :
				config(config_) {}

		public:
			LightGridConfig config;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "light-grid-read";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("lightGridRead"));
				const auto grid = declareLightGrid(builder_, config);
				for (const auto buffer : { grid.list, grid.cells, grid.pool, grid.state }) {
					std::ignore = builder_.readback(buffer);
				}
			}
		};

		/** Lists every light in every cell, which makes the forward shader loop over all of them. */
		class AllLightsBlock final :
			public EffectBlock {
		public:
			AllLightsBlock(ref<const sptr<graphics::Device>> device_, ref<const Lights> lights_);

		public:
			HostBuffer list;
			HostBuffer cells;
			HostBuffer pool;
			HostBuffer state;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "all-lights";
			}

			void declare(ref<BlockBuilder> builder_) const override;

			void addImports(ref<ImportMap> imports_) const;
		};

		class LightGridGpu :
			public SceneGpu {
		protected:
			SceneInputs inputs {};

		protected:
			void SetUp() override;

			[[nodiscard]] GridData cull(ref<const Lights> lights_, const LightGridConfig config_ = {});

			void expectMatches(ref<const GridData> data_, ref<const Lights> lights_, const LightGridConfig config_ = {});

			[[nodiscard]] Vector<u32> shade(
				ref<const Lights> lights_,
				const bool all_,
				const math::fvec3 sun_ = FixedCamera {}.light,
				const u32 sunSlot_ = 0uL
			);

			[[nodiscard]] Vector<u32> read(ref<GraphRenderer> renderer_, const StringView name_, ref<const ImportMap> imports_);
		};

		[[nodiscard]] ImportedResource imported(ref<const HostBuffer> buffer_);

		[[nodiscard]] s32 worstHalfStep(ref<const Vector<u32>> left_, ref<const Vector<u32>> right_);

		[[nodiscard]] Lights pointLights(const u32 count_);

		[[nodiscard]] Lights spotLights(const u32 count_);

		[[nodiscard]] Lights cubeLights(const u32 count_);
	}

	TEST_F(LightGridGpu, PointAndSpotLightsMatchALoopOverAll) {
		for (const auto& lights : { pointLights(300uL), spotLights(300uL) }) {
			SCOPED_TRACE(lights.front().type == graphics::LightType::eSpot ? "spot lights" : "point lights");
			const auto data = cull(lights);
			EXPECT_GT(data.state.visibleLights, 32uL);
			expectMatches(data, lights);
		}
	}

	TEST_F(LightGridGpu, MixedLightsAndReleasedSlotsMatchALoopOverAll) {
		auto lights = pointLights(100uL);
		lights.append_range(spotLights(100uL));
		for (auto at = 0uz; at < lights.size(); at += 7uz) {
			lights[at] = graphics::GlslLight {};
		}
		lights[40uz] = graphics::makeDirectionalLight({ 1.F, 1.F, 1.F }, { 0.F, -1.F, 0.F });
		lights[150uz] = graphics::makeDirectionalLight({ 1.F, 1.F, 1.F }, { 0.F, -1.F, 0.F });

		const auto data = cull(lights);
		EXPECT_EQ(data.state.directionalLights, 2uL);
		EXPECT_EQ(data.list[0], 40uL);
		EXPECT_EQ(data.list[1], 150uL);
		expectMatches(data, lights);
	}

	TEST_F(LightGridGpu, ALightAroundTheCameraMatches) {
		// the camera of `FixedCamera` is at z = -1.3
		const auto lights = Lights {
			graphics::makePointLight({ 1.F, 1.F, 1.F }, { .1F, .2F, -1.5F }, 3.F),
			graphics::makePointLight({ 1.F, 1.F, 1.F }, { 0.F, 0.F, -40.F }, 5.F)
		};
		const auto data = cull(lights);
		EXPECT_EQ(data.state.visibleLights, 1uL);
		expectMatches(data, lights);
	}

	TEST_F(LightGridGpu, ASceneWithoutLightsIsEmpty) {
		const auto lights = Lights { graphics::GlslLight {} };
		const auto data = cull(lights);
		EXPECT_EQ(data.state.visibleLights, 0uL);
		EXPECT_EQ(data.state.poolWords, 0uL);
		expectMatches(data, lights);
	}

	TEST_F(LightGridGpu, LightsPastTheLimitAreDroppedAndCounted) {
		const auto lights = pointLights(300uL);
		const auto full = cull(lights);

		constexpr auto config = LightGridConfig { .maxVisibleLights = 16uL };
		const auto data = cull(lights, config);
		EXPECT_EQ(data.state.visibleLights, 16uL);
		EXPECT_EQ(data.state.droppedVisible, full.state.visibleLights - 16uL);
		for (auto at = 0uz; at < 16uz; ++at) {
			EXPECT_EQ(data.list[maxDirectionalLights + at], full.list[maxDirectionalLights + at]);
		}

		const auto suns = Lights(6uz, graphics::makeDirectionalLight({ 1.F, 1.F, 1.F }, { 0.F, -1.F, 0.F }));
		const auto directional = cull(suns);
		EXPECT_EQ(directional.state.directionalLights, maxDirectionalLights);
		EXPECT_EQ(directional.state.droppedDirectional, 6uL - maxDirectionalLights);
	}

	TEST_F(LightGridGpu, AFullPoolLeavesWholeCellsEmpty) {
		const auto lights = Lights(200uz, graphics::makePointLight({ 1.F, 1.F, 1.F }, { 0.F, 0.F, 0.F }, 5000.F));
		constexpr auto config = LightGridConfig { .density = 8uL };
		const auto data = cull(lights, config);

		auto empty = 0uL;
		for (auto cell = 0uz; cell * 2uz < data.cells.size(); ++cell) {
			const auto count = data.cells[cell * 2uz + 1uz];
			empty += count == 0uL ? 1uL : 0uL;
			if (count != 0uL) {
				ASSERT_EQ(count, 200uL);
				ASSERT_LE(data.cells[cell * 2uz] + 100uz, data.pool.size());
			}
		}
		EXPECT_GT(empty, 0uL);
		EXPECT_LT(empty, data.cells.size() / 2uz);
		EXPECT_EQ(data.state.droppedCells, empty);
		EXPECT_EQ(data.state.poolWords, data.cells.size() / 2uz * 100uz);
		EXPECT_TRUE(validation().messages().empty());
	}

	TEST_F(LightGridGpu, ShadingMatchesALoopOverAllLights) {
		const auto lights = cubeLights(60uL);
		const auto culled = shade(lights, false);
		const auto all = shade(lights, true);
		const auto unlit = shade(Lights { graphics::GlslLight {} }, false);
		ASSERT_FALSE(all.empty());
		ASSERT_EQ(culled.size(), all.size());
		ASSERT_EQ(unlit.size(), all.size());

		auto lit = 0uz;
		for (auto word = 0uz; word < all.size(); ++word) {
			lit += all[word] != unlit[word] ? 1uz : 0uz;
		}
		EXPECT_LE(worstHalfStep(culled, all), 2) << "half steps between the culled image and the loop over all lights";
		EXPECT_GT(lit, all.size() / 10uz);
	}

	TEST_F(LightGridGpu, OnlyTheLightOfTheShadowMapIsShadowed) {
		// the camera sees only the front of the cube, which the cube hides from the light behind it
		const auto behind = math::fvec3 { 0.F, 0.F, -1.F };
		const auto back = graphics::makeDirectionalLight({ 1.F, 1.F, 1.F }, behind);
		const auto front = graphics::makeDirectionalLight({ 1.F, 1.F, 1.F }, { 0.F, 0.F, 1.F });

		const auto alone = shade(Lights { front }, false, behind, graphics::noShadowLight);
		const auto shadowed = shade(Lights { front }, false, behind, 0uL);
		const auto unlit = shade(Lights { graphics::GlslLight {} }, false);
		ASSERT_FALSE(alone.empty());
		ASSERT_EQ(shadowed.size(), alone.size());
		ASSERT_EQ(unlit.size(), alone.size());

		const auto added = worstHalfStep(alone, unlit);

		for (const auto backSlot : { 0uL, 1uL }) {
			SCOPED_TRACE(backSlot);
			const auto lights = backSlot == 0uL ? Lights { back, front } : Lights { front, back };
			const auto image = shade(lights, false, behind, backSlot);
			ASSERT_EQ(image.size(), alone.size());

			EXPECT_LE(worstHalfStep(image, alone), 2);
			EXPECT_GT(worstHalfStep(image, shadowed), added / 2) << "the front light adds " << added;
		}
	}

	TEST_F(LightGridGpu, ALightOfOneColourAddsThatColour) {
		const auto shadeColour = [&](ref<const math::fvec3> colour_) {
			return shade(Lights { graphics::makePointLight(colour_, { 0.F, 0.F, -.8F }, 1.F) }, false);
		};
		const auto unlit = shade(Lights { graphics::GlslLight {} }, false);
		// the surface is grey, so each channel of the white image is what a light of that colour alone has to add
		const auto white = shadeColour({ 1.F, 1.F, 1.F });
		ASSERT_FALSE(white.empty());
		ASSERT_EQ(unlit.size(), white.size());

		const auto colours = std::array { math::fvec3 { 1.F, 0.F, 0.F }, math::fvec3 { 0.F, 1.F, 0.F }, math::fvec3 { 0.F, 0.F, 1.F } };
		for (auto colour = 0uz; colour < colours.size(); ++colour) {
			SCOPED_TRACE("rgb"sv[colour]);
			const auto image = shadeColour(colours[colour]);
			ASSERT_EQ(image.size(), white.size());

			auto worst = 0;
			auto lit = 0uz;
			for (auto half = 0uz; half < image.size() * 2uz; ++half) {
				const auto valueOf = [half](ref<const Vector<u32>> image_) {
					return static_cast<s32>((image_[half / 2uz] >> (half % 2uz * 16uz)) & 0xFFFFuL);
				};
				const auto own = half % 4uz == colour;
				worst = std::max(worst, std::abs(valueOf(image) - valueOf(own ? white : unlit)));
				lit += own && valueOf(image) != valueOf(unlit) ? 1uz : 0uz;
			}
			EXPECT_LE(worst, 2) << "half steps between the image and the expected colour";
			EXPECT_GT(lit, image.size() / 20uz);
		}
	}

	/**/

	namespace {
		AllLightsBlock::AllLightsBlock(ref<const sptr<graphics::Device>> device_, ref<const Lights> lights_) :
			list(device_, (maxDirectionalLights + lights_.size()) * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_SRC_BIT),
			cells(
				device_,
				u64 { (gridExtent.x + 63u) / 64u } * ((gridExtent.y + 63u) / 64u) * lightSliceCount * sizeof(math::uivec2),
				VK_BUFFER_USAGE_TRANSFER_SRC_BIT
			),
			pool(device_, (lights_.size() + 1uz) / 2uz * sizeof(u32), VK_BUFFER_USAGE_TRANSFER_SRC_BIT),
			state(device_, sizeof(LightGridState), VK_BUFFER_USAGE_TRANSFER_SRC_BIT) {
			const auto count = static_cast<u32>(lights_.size());
			for (auto at = 0uL; at < maxDirectionalLights; ++at) {
				list.words()[at] = 0uL;
			}
			for (auto at = 0uL; at < count; ++at) {
				list.words()[maxDirectionalLights + at] = at;
			}
			for (auto at = 0uz; at < cells.words().size(); ++at) {
				cells.words()[at] = at % 2uz == 0uz ? 0uL : count;
			}
			for (auto at = 0uL; at < pool.words().size(); ++at) {
				pool.words()[at] = (at * 2uL) | ((at * 2uL + 1uL) << 16uL);
			}

			const auto counters = LightGridState { .visibleLights = count, .tested = 1uL, .built = 1uL };
			std::memcpy(state.words().data(), &counters, sizeof(counters));
		}

		void AllLightsBlock::declare(ref<BlockBuilder> builder_) const {
			builder_.provides(feature("sceneLights"));

			const auto grid = declareLightGrid(builder_, {});
			const auto copy = [&](const StringView name_, ref<const HostBuffer> source_, const ResourceHandle target_) {
				const auto bytes = u64 { source_.words().size_bytes() };
				const auto source = builder_.import(
					name_,
					BufferDesc { .size = fixedSize(bytes) },
					RestingState { vk::ImageLayout::eUndefined, Access::eTransferSrc }
				);
				builder_.pass(
					name_,
					BodyFactory { [source, target_, bytes] {
						return makeBody<LambdaBody>(
							[source, target_, bytes](ref<PassContext> context_) {
								context_.commands().copyBuffer(source, target_, bytes);
							}
						);
					} }
				)
					.kind(PassKind::eTransfer)
					.before(slot("lighting"))
					.reads(source, Access::eTransferSrc)
					.writes(target_, Access::eTransferDst);
			};
			copy("allLightsList", list, grid.list);
			copy("allLightsCells", cells, grid.cells);
			copy("allLightsPool", pool, grid.pool);
			copy("allLightsState", state, grid.state);
		}

		void AllLightsBlock::addImports(ref<ImportMap> imports_) const {
			imports_.emplace("allLightsList", imported(list));
			imports_.emplace("allLightsCells", imported(cells));
			imports_.emplace("allLightsPool", imported(pool));
			imports_.emplace("allLightsState", imported(state));
		}

		void LightGridGpu::SetUp() {
			SceneGpu::SetUp();
			const auto camera = FixedCamera {};
			inputs.view = camera.view;
			inputs.projection = camera.projection;
		}

		GridData LightGridGpu::cull(ref<const Lights> lights_, const LightGridConfig config_) {
			const auto buffer = HostBuffer { device(), lights_.size() * sizeof(graphics::GlslLight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
			std::memcpy(buffer.words().data(), lights_.data(), lights_.size() * sizeof(graphics::GlslLight));
			inputs.lightInfo.lightCount = static_cast<u32>(lights_.size());

			auto blocks = BlockRegistry {};
			// the culling takes the size of the view from the scene colour, so something has to use it
			mustAdd(blocks, make_uptr<ClearSceneColorBlock>());
			mustAdd(blocks, make_uptr<SceneHostReadBlock>(false));
			mustAdd(blocks, make_uptr<LightGridBlock>(makeLightGridEffects(), &inputs, sceneColorFormat, config_));
			mustAdd(blocks, make_uptr<LightGridReadBlock>(config_));
			features = FeatureSet { feature("sceneClear"), feature("sceneReadback"), feature("sceneLights"), feature("lightGridRead") };

			auto imports = ImportMap {};
			imports.emplace("sceneLights", imported(buffer));

			auto renderer = GraphRenderer { makeSceneShape(), blocks, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			// the first frame that ran every pass, then one more: cells take their pool words in a different order every frame
			std::ignore = read(renderer, "lightState", imports);
			auto data = GridData {};
			auto state = Vector<u32> {};
			awaitOnFiber(
				[&] {
					const auto extent = TargetExtent { .extent = math::uivec3 { gridExtent.x, gridExtent.y, 1 } };
					const auto target = FrameTarget { .key = targetKey, .extent = extent, .slot = 0uL };
					const auto result = renderer.frame(target, features, Settings {}, ReadbackProbe::maxFrames, SwitchState {}, imports);
					EXPECT_TRUE(result.rendered);
					EXPECT_EQ(result.skipped, 0uL);
					for (const auto& entry : result.readbacks) {
						renderer.vkTimeline().waitable(entry.value)->wait();
						auto words = wordsOf(entry.ring->read(entry.slot));
						entry.ring->release(entry.slot);
						if (entry.name == "lightList") {
							data.list = std::move(words);

						} else if (entry.name == "lightCells") {
							data.cells = std::move(words);

						} else if (entry.name == "lightPool") {
							data.pool = std::move(words);

						} else if (entry.name == "lightState") {
							state = std::move(words);
						}
					}
				}
			);
			EXPECT_EQ(state.size() * sizeof(u32), sizeof(LightGridState));
			if (state.size() * sizeof(u32) == sizeof(LightGridState)) {
				std::memcpy(&data.state, state.data(), sizeof(LightGridState));
			}
			device()->vkDevice().waitIdle();

			EXPECT_EQ(data.state.tested, 1uL);
			EXPECT_EQ(data.state.built, 1uL);
			return data;
		}

		void LightGridGpu::expectMatches(ref<const GridData> data_, ref<const Lights> lights_, const LightGridConfig config_) {
			const auto params = makeLightGridParams(
				inputs.view,
				inputs.projection,
				static_cast<u32>(lights_.size()),
				gridExtent,
				config_
			);
			ASSERT_EQ(data_.cells.size(), u64 { params.tiles.x } * params.tiles.y * lightSliceCount * 2uLL);
			ASSERT_GE(data_.pool.size(), params.poolWords);
			ASSERT_EQ(data_.state.droppedCells, 0uL);

			ASSERT_GE(data_.list.size(), u64 { maxDirectionalLights } + data_.state.visibleLights);
			const auto visible = std::span { data_.list }.subspan(maxDirectionalLights, data_.state.visibleLights);
			ASSERT_TRUE(std::ranges::is_sorted(visible, std::ranges::less_equal {})) << "the visible lights keep the order of the pool";
			ASSERT_TRUE(visible.empty() || visible.back() < lights_.size());

			const auto centreOf = [&](ref<const graphics::GlslLight> light_) {
				return inputs.view * math::vec4 { light_.position.x, light_.position.y, light_.position.z, 1.F };
			};
			const auto sliceStart = [&](const u32 slice_) {
				return slice_ == 0uL ? 0.F : params.sliceNear * std::exp(static_cast<float>(slice_ - 1uL) / params.sliceScale);
			};

			auto lists = Vector<Vector<u32>>(data_.cells.size() / 2uz);
			auto words = 0uL;
			for (auto cell = 0uL; cell < lists.size(); ++cell) {
				const auto first = data_.cells[cell * 2uz];
				const auto count = data_.cells[cell * 2uz + 1uz];
				ASSERT_LE(count, data_.state.visibleLights);
				if (count == 0uL) {
					continue;
				}

				words += (count + 1uL) / 2uL;
				ASSERT_LE(first + (count + 1uL) / 2uL, params.poolWords);

				const auto x = static_cast<float>(cell % params.tiles.x) * 64.F;
				const auto y = static_cast<float>(cell / params.tiles.x % params.tiles.y) * 64.F;
				const auto slice = cell / (params.tiles.x * params.tiles.y);
				const auto near = sliceStart(slice);
				const auto far = slice + 1uL == lightSliceCount ? 1e9F : sliceStart(slice + 1uL);
				const auto axis = [&](const float value_, const float slope0_, const float slope1_) {
					const auto [low, high] = std::minmax({ slope0_ * near, slope0_ * far, slope1_ * near, slope1_ * far });
					return std::max({ low - value_, value_ - high, 0.F });
				};

				for (auto at = 0uL; at < count; ++at) {
					const auto id = (data_.pool[first + at / 2uL] >> (at % 2uL * 16uL)) & 0xFFFFuL;
					ASSERT_LT(id, data_.state.visibleLights);
					ASSERT_TRUE(lists[cell].empty() || lists[cell].back() < id) << "ids ascend inside a cell";
					lists[cell].push_back(id);

					const auto& light = lights_[data_.list[maxDirectionalLights + id]];
					const auto centre = centreOf(light);
					const auto dx = axis(centre.x, x * params.slope.x + params.slope.z, (x + 64.F) * params.slope.x + params.slope.z);
					const auto dy = axis(centre.y, y * params.slope.y + params.slope.w, (y + 64.F) * params.slope.y + params.slope.w);
					const auto dz = std::max({ near - centre.z, centre.z - far, 0.F });
					ASSERT_LE(std::sqrt(dx * dx + dy * dy + dz * dz), light.limit * 1.01F + .01F) << "cell " << cell << " lists light " << id;
				}
			}
			EXPECT_EQ(words, data_.state.poolWords);

			auto random = std::mt19937 { 7u };
			auto unit = std::uniform_real_distribution<float> { -1.F, 1.F };
			auto found = 0uz;
			for (auto slot = 0uL; slot < lights_.size(); ++slot) {
				const auto& light = lights_[slot];
				if (light.type != graphics::LightType::ePoint && light.type != graphics::LightType::eSpot) {
					ASSERT_FALSE(std::ranges::binary_search(visible, slot));
					continue;
				}

				const auto centre = centreOf(light);
				for (auto sample = 0uL; sample < 400uL; ++sample) {
					const auto dx = unit(random);
					const auto dy = unit(random);
					const auto dz = unit(random);
					if (dx * dx + dy * dy + dz * dz > 1.F) {
						continue;
					}

					const auto depth = centre.z + dz * light.limit;
					const auto px = ((centre.x + dx * light.limit) / depth - params.slope.z) / params.slope.x;
					const auto py = ((centre.y + dy * light.limit) / depth - params.slope.w) / params.slope.y;
					if (depth <= .01F || px < 0.F || py < 0.F || px >= params.size.x || py >= params.size.y) {
						continue;
					}

					const auto id = static_cast<u32>(std::ranges::lower_bound(visible, slot) - visible.begin());
					ASSERT_TRUE(id < visible.size() && visible[id] == slot) << "light " << slot << " reaches the view";
					const auto cell = (lightSliceOf(depth) * params.tiles.y + static_cast<u32>(py) / 64uL) * params.tiles.x + static_cast<u32>(px) / 64uL;
					ASSERT_TRUE(std::ranges::binary_search(lists[cell], id)) << "light " << slot << " is missing in cell " << cell;
					++found;
				}
			}
			EXPECT_TRUE(found > 0uz || data_.state.visibleLights == 0uL);
			EXPECT_TRUE(validation().messages().empty());
		}

		Vector<u32> LightGridGpu::shade(ref<const Lights> lights_, const bool all_, const math::fvec3 sun_, const u32 sunSlot_) {
			auto reference = all_ ? make_uptr<AllLightsBlock>(device(), lights_) : uptr<AllLightsBlock> {};
			const auto block = reference.get();
			const auto reader = ShaderReader { readShader };
			auto scene = MaterialScene { device(), reader, sun_, { .8F, .8F, .8F, 1.F }, true, std::move(reference) };
			scene.inputs.sunShadow.lightSlot = sunSlot_;

			const auto buffer = HostBuffer { device(), lights_.size() * sizeof(graphics::GlslLight), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
			std::memcpy(buffer.words().data(), lights_.data(), lights_.size() * sizeof(graphics::GlslLight));
			scene.inputs.lightInfo.lightCount = static_cast<u32>(lights_.size());
			scene.imports.insert_or_assign("sceneLights", imported(buffer));
			if (block != nullptr) {
				block->addImports(scene.imports);
			}

			mustAdd(scene.registry, make_uptr<SceneHostReadBlock>(false));
			features = scene.features;
			features.push_back(feature("sceneReadback"));

			auto renderer = GraphRenderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			auto image = read(renderer, "sceneColor", scene.imports);
			device()->vkDevice().waitIdle();
			EXPECT_TRUE(validation().messages().empty());
			return image;
		}

		Vector<u32> LightGridGpu::read(ref<GraphRenderer> renderer_, const StringView name_, ref<const ImportMap> imports_) {
			auto words = Vector<u32> {};
			awaitOnFiber(
				[&] {
					auto probe = ReadbackProbe { renderer_, cache.get(), name_ };
					const auto extent = TargetExtent { .extent = math::uivec3 { gridExtent.x, gridExtent.y, 1 } };
					const auto stop = probe.run(1uL, FrameTarget { .key = targetKey, .extent = extent, .slot = 0uL }, features, imports_);
					if (stop != ProbeStop::eDelivered) {
						ADD_FAILURE() << "no readback of " << std::string_view { name_ } << ": " << static_cast<u32>(stop);
						return;
					}

					words = probe.latest()->data;
				}
			);
			return words;
		}

		ImportedResource imported(ref<const HostBuffer> buffer_) {
			return ImportedResource {
				DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { buffer_.buffer.buffer }, .size = buffer_.words().size_bytes() },
				contentSerial()
			};
		}

		s32 worstHalfStep(ref<const Vector<u32>> left_, ref<const Vector<u32>> right_) {
			auto worst = 0;
			for (const auto& [left, right] : std::views::zip(left_, right_)) {
				for (const auto shift : { 0uL, 16uL }) {
					// the colours are positive halves, so their bits are ordered
					const auto leftBits = static_cast<s32>((left >> shift) & 0xFFFFuL);
					const auto rightBits = static_cast<s32>((right >> shift) & 0xFFFFuL);
					worst = std::max(worst, std::abs(leftBits - rightBits));
				}
			}

			return worst;
		}

		Lights pointLights(const u32 count_) {
			auto random = std::mt19937 { 1u };
			auto unit = std::uniform_real_distribution<float> { 0.F, 1.F };
			auto lights = Lights {};
			for (auto at = 0uL; at < count_; ++at) {
				const auto x = unit(random) * 60.F - 30.F;
				const auto y = unit(random) * 60.F - 30.F;
				const auto z = unit(random) * 90.F - 10.F;
				lights.push_back(graphics::makePointLight({ 1.F, 1.F, 1.F }, { x, y, z }, .5F + unit(random) * 8.F));
			}
			return lights;
		}

		Lights spotLights(const u32 count_) {
			auto lights = Lights {};
			for (const auto& light : pointLights(count_)) {
				const auto position = math::fvec3 { light.position.x, light.position.y, light.position.z };
				lights.push_back(graphics::makeSpotLight({ 1.F, 1.F, 1.F }, position, { .6F, -.8F, 0.F }, light.limit, 15.F, 30.F));
			}
			return lights;
		}

		Lights cubeLights(const u32 count_) {
			auto random = std::mt19937 { 3u };
			auto unit = std::uniform_real_distribution<float> { 0.F, 1.F };
			auto lights = Lights {};
			for (auto at = 0uL; at < count_; ++at) {
				const auto position = math::fvec3 { unit(random) * 1.4F - .7F, unit(random) * 1.4F - .7F, -.6F - unit(random) * .4F };
				const auto limit = .15F + unit(random) * .5F;
				const auto colour = math::fvec3 { .1F + unit(random), .1F + unit(random), .1F + unit(random) };
				lights.push_back(
					at % 3uL == 0uL ?
						graphics::makeSpotLight(colour, position, { 0.F, 0.F, 1.F }, limit, 20.F, 40.F) :
						graphics::makePointLight(colour, position, limit)
				);
			}
			return lights;
		}
	}
}
