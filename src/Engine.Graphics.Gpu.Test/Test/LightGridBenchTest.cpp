#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/DebugBuild.hpp"
#include "../Harness/SceneGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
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

		constexpr auto warmUpFrames = 50uL;
		constexpr auto timedFrames = 200uL;
		constexpr auto repeats = 7uL;
		constexpr auto lightCounts = std::array { 256uL, 1024uL, 4096uL };
		constexpr auto resolutions = std::array { math::uivec2 { 2560uL, 1440uL }, math::uivec2 { 3840uL, 2160uL } };
		constexpr auto aspect = 16.F / 9.F;
		/** `FixedCamera` sits at z = -1.3 and looks along +z, so world z is the depth minus this. */
		constexpr auto cameraBack = 1.3F;

		/** Query 0 opens the grid build, 1 closes it and opens the forward pass, 2 closes that. */
		constexpr auto queryCount = 3uL;

		/** Its no-op write of the grid state chains it to the passes around it. */
		render::graph::PassBuilder declareStamp(
			ref<BlockBuilder> builder_,
			const StringView name_,
			const ResourceHandle state_,
			const ptr<graphics::TimestampPool> timestamps_,
			const u32 query_
		);

		class TimedGridBlock final :
			public EffectBlock {
		public:
			explicit TimedGridBlock(const ptr<graphics::TimestampPool> timestamps_) :
				timestamps(timestamps_),
				grid(makeLightGridEffects(), &inputs, sceneColorFormat, LightGridConfig {}) {}

		public:
			ptr<graphics::TimestampPool> timestamps;
			SceneInputs inputs {};
			LightGridBlock grid;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "timed-light-grid";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				const auto state = declareLightGrid(builder_, LightGridConfig {}).state;
				auto begin = declareStamp(builder_, "benchBuildBegin", state, timestamps, 0uL);
				begin.before(slot("lighting"));
				// reads what the forward pass samples and loads, so none of its producers runs inside a timed region
				const auto images = declareBrdfImages(builder_);
				for (const auto image : { images.lut, images.prefilter, images.irradiance, declareShadowMap(builder_) }) {
					begin.reads(image, Access::eSampled);
				}
				begin.reads(importSceneInstances(builder_, &inputs), Access::eStorageRead);
				begin.reads(importSceneLights(builder_, &inputs), Access::eStorageRead);
				grid.declare(builder_);
				declareStamp(builder_, "benchBuildEnd", state, timestamps, 1uL).before(slot("lighting"));
			}
		};

		/** Register it after the forward block. */
		class ForwardEndBlock final :
			public EffectBlock {
		public:
			explicit ForwardEndBlock(const ptr<graphics::TimestampPool> timestamps_) :
				timestamps(timestamps_) {}

		public:
			ptr<graphics::TimestampPool> timestamps;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "forward-end";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("benchForwardEnd"));
				const auto state = declareLightGrid(builder_, LightGridConfig {}).state;
				declareStamp(builder_, "benchForwardEnd", state, timestamps, 2uL).in(slot("lighting"));
				std::ignore = builder_.readback(state);
			}
		};

		struct Config {
			u32 lights;
			bool clustered;
			math::uivec2 extent;
		};

		struct Sample {
			f64 build = 0.;
			f64 forward = 0.;
			LightGridState state {};
		};

		[[nodiscard]] Lights makeLights(u32 count_, bool clustered_);

		void placeGround(ref<HostBuffer> instances_);

		[[nodiscard]] f64 median(Vector<f64> values_);

		class LightGridBenchGpu :
			public SceneGpu {
		protected:
			[[nodiscard]] Sample measure(ref<const Config> config_);
		};
	}

	TEST_F(LightGridBenchGpu, DISABLED_BuildAndForwardCost) {
		if (debugBuild) {
			GTEST_SKIP() << debugRefusal;
		}

		auto configs = Vector<Config> {};
		for (const auto extent : resolutions) {
			for (const auto count : lightCounts) {
				configs.emplace_back(count, false, extent);
				configs.emplace_back(count, true, extent);
			}
		}

		auto samples = Vector<Vector<Sample>>(configs.size());
		for (auto repeat = 0uL; repeat < repeats; ++repeat) {
			for (auto at = 0uz; at < configs.size(); ++at) {
				samples[at].push_back(measure(configs[at]));
				ASSERT_FALSE(HasFailure());
			}
		}

		std::cout << "GPU ms as median [min, max] over " << repeats << " repeats of the median of " << timedFrames << " frames\n";
		for (auto at = 0uz; at < configs.size(); ++at) {
			const auto& config = configs[at];
			const auto spread = [&](const auto member_) {
				auto values = Vector<f64> {};
				for (const auto& sample : samples[at]) {
					values.push_back(sample.*member_);
				}
				const auto [low, high] = std::ranges::minmax(values);
				return std::format("{:.3f} [{:.3f}, {:.3f}]", median(values), low, high);
			};

			const auto& state = samples[at].back().state;
			std::cout << std::format(
				"{}x{} lights {:4} {:9} build {} forward {} visibleLights {} poolWords {} droppedCells {}\n",
				config.extent.x,
				config.extent.y,
				config.lights,
				config.clustered ? "clustered" : "spread",
				spread(&Sample::build),
				spread(&Sample::forward),
				state.visibleLights,
				state.poolWords,
				state.droppedCells
			);
		}
		std::cout.flush();
	}

	/**/

	namespace {
		render::graph::PassBuilder declareStamp(
			ref<BlockBuilder> builder_,
			const StringView name_,
			const ResourceHandle state_,
			const ptr<graphics::TimestampPool> timestamps_,
			const u32 query_
		) {
			const auto record = [timestamps_, query_](ref<PassContext> context_) {
				if (query_ == 0uL) {
					context_.commands().resetTimestamps(*timestamps_, 0uL, queryCount);
				}
				context_.commands().writeTimestamp(*timestamps_, query_, vk::PipelineStageFlagBits2::eBottomOfPipe);
			};
			auto pass = builder_.pass(name_, BodyFactory { [record] { return makeBody<LambdaBody>(record); } });
			pass.kind(PassKind::eCompute);
			pass.writes(state_, Access::eStorageWrite);
			return pass;
		}

		Lights makeLights(const u32 count_, const bool clustered_) {
			auto random = std::mt19937 { 631u };
			auto unit = std::uniform_real_distribution<float> { 0.F, 1.F };
			const auto signedUnit = [&] { return unit(random) * 2.F - 1.F; };
			const auto inFrustum = [&] {
				const auto depth = unit(random) * 300.F;
				const auto x = signedUnit() * depth * aspect;
				const auto y = signedUnit() * depth;
				return math::fvec3 { x, y, depth - cameraBack };
			};

			auto groups = std::array<math::fvec3, 6> {};
			for (auto& group : groups) {
				group = inFrustum();
			}

			auto lights = Lights {};
			for (auto at = 0uL; at < count_; ++at) {
				auto position = inFrustum();
				if (clustered_ && at % 5uL != 4uL) {
					auto offset = math::fvec3 {};
					do {
						offset = math::fvec3 { signedUnit(), signedUnit(), signedUnit() };
					} while (offset.x * offset.x + offset.y * offset.y + offset.z * offset.z > 1.F);
					const auto& centre = groups[at % groups.size()];
					position = math::fvec3 { centre.x + offset.x * 15.F, centre.y + offset.y * 15.F, centre.z + offset.z * 15.F };
				}

				const auto range = unit(random) < .9F ? 3.F + unit(random) * 9.F : 20.F + unit(random) * 30.F;
				lights.push_back(
					at % 2uL == 0uL ?
						graphics::makePointLight({ 1.F, 1.F, 1.F }, position, range) :
						graphics::makeSpotLight({ 1.F, 1.F, 1.F }, position, { .6F, -.8F, 0.F }, range, 15.F, 30.F)
				);
			}
			return lights;
		}

		void placeGround(ref<HostBuffer> instances_) {
			// depth = slope * y + 5 + 5 * slope on the front face, which meets the frustum edges at 5 m and 300 m
			constexpr auto slope = 295.F / 305.F;
			constexpr auto height = 310.F;
			constexpr auto centre = 147.5F;
			constexpr auto thickness = .1F;
			constexpr auto back = slope * centre + 5.F + 5.F * slope - cameraBack + thickness / 2.F;
			constexpr auto matrix = std::array {
				1100.F, 0.F, 0.F, 0.F,
				0.F, height, slope * height, 0.F,
				0.F, 0.F, thickness, 0.F,
				0.F, centre, back, 1.F
			};
			for (auto at = 0uz; at < matrix.size(); ++at) {
				instances_.words()[at] = std::bit_cast<u32>(matrix[at]);
			}
		}

		f64 median(Vector<f64> values_) {
			std::ranges::sort(values_);
			const auto half = values_.size() / 2uz;
			return values_.size() % 2uz == 1uz ? values_[half] : (values_[half - 1uz] + values_[half]) / 2.;
		}

		Sample LightGridBenchGpu::measure(ref<const Config> config_) {
			auto timestamps = graphics::TimestampPool { device(), queryCount };
			auto block = make_uptr<TimedGridBlock>(&timestamps);
			auto& grid = *block;
			const auto reader = ShaderReader { readShader };
			auto scene = MaterialScene { device(), reader, FixedCamera {}.light, { .8F, .8F, .8F, 1.F }, true, std::move(block) };

			graphics::scene::SceneViewEye eye;
			eye.updateProjection(math::perspective(math::pih_f, aspect, .1F, 512.F));
			scene.inputs.projection = eye.getProjectionMatrix();
			scene.inputs.sunShadow = graphics::computeDirectionalCascades(
				scene.inputs.view, scene.inputs.projection, FixedCamera {}.light
			);
			placeGround(scene.cube.instances);

			const auto lights = makeLights(config_.lights, config_.clustered);
			const auto bytes = lights.size() * sizeof(graphics::GlslLight);
			auto buffer = HostBuffer { device(), bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
			std::memcpy(buffer.words().data(), lights.data(), bytes);
			scene.imports.insert_or_assign(
				"sceneLights",
				ImportedResource {
					DeviceResource { .image = vk::Image {}, .buffer = vk::Buffer { buffer.buffer.buffer }, .size = bytes },
					contentSerial()
				}
			);
			scene.inputs.lightInfo.lightCount = config_.lights;
			grid.inputs = scene.inputs;

			mustAdd(scene.registry, make_uptr<ForwardEndBlock>(&timestamps));
			features = scene.features;
			// the sky pass writes the colour target ahead of the forward pass and would land inside a timed region
			std::erase(features, feature("sceneSky"));
			features.push_back(feature("benchForwardEnd"));

			auto graph = expand(makeSceneShape(), scene.registry, features);
			if (not graph.has_value()) {
				ADD_FAILURE() << "the graph does not expand";
				return {};
			}

			const auto diagnostics = validate(graph.value());
			for (const auto& diagnostic : diagnostics) {
				ADD_FAILURE() << diagnostic.message();
			}

			if (not diagnostics.empty()) {
				return {};
			}

			prune(graph.value());
			auto passes = Vector<String> {};
			for (const auto pass : order(graph.value())) {
				passes.emplace_back(graph.value().declaration.passes[pass.index].name);
			}

			const auto expected = std::array<StringView, 8> {
				"benchBuildBegin", "lights::clear", "lights::test",   "lights::compact",
				"lights::grid",    "benchBuildEnd", "forwardMaterial", "benchForwardEnd"
			};
			const auto sameName = [](ref<const String> pass_, const StringView name_) { return StringView { pass_ } == name_; };
			if (std::ranges::search(passes, expected, sameName).empty()) {
				auto actual = std::string {};
				for (const auto& pass : passes) {
					actual += std::format(" {}", std::string_view { pass.data(), pass.size() });
				}
				ADD_FAILURE() << "the timed passes are not contiguous:" << actual;
				return {};
			}

			auto renderer = GraphRenderer { makeSceneShape(), scene.registry, GraphPolicy {}, device(), *_scheduler, *source, source.get() };
			auto sample = Sample {};
			awaitOnFiber(
				[&] {
					auto probe = ReadbackProbe { renderer, cache.get(), "lightState" };
					const auto extent = TargetExtent { .extent = math::uivec3 { config_.extent.x, config_.extent.y, 1 } };
					const auto target = FrameTarget { .key = targetKey, .extent = extent, .slot = 0uL };
					const auto stop = probe.run(warmUpFrames, target, features, scene.imports);
					if (stop != ProbeStop::eDelivered) {
						ADD_FAILURE() << "warm up did not deliver: " << static_cast<u32>(stop);
						return;
					}

					auto build = Vector<f64> {};
					auto forward = Vector<f64> {};
					const auto milliseconds = [&](const u64 from_, const u64 to_) {
						return graphics::timestampIntervalNs(from_, to_, timestamps.validBits(), timestamps.period()) * 1e-6;
					};
					for (auto frame = 0uL; frame < timedFrames; ++frame) {
						if (not probe.frame(target, features, ReadbackProbe::maxFrames + frame, scene.imports)) {
							ADD_FAILURE() << "timed frame " << frame << " did not finish";
							return;
						}

						const auto ticks = timestamps.read();
						if (ticks.size() != queryCount) {
							ADD_FAILURE() << "no timestamps in timed frame " << frame;
							return;
						}

						build.push_back(milliseconds(ticks[0], ticks[1]));
						forward.push_back(milliseconds(ticks[1], ticks[2]));
					}

					sample.build = median(std::move(build));
					sample.forward = median(std::move(forward));
					std::memcpy(&sample.state, probe.latest()->data.data(), sizeof(sample.state));
				}
			);
			device()->vkDevice().waitIdle();
			EXPECT_TRUE(validation().messages().empty());
			return sample;
		}
	}
}
