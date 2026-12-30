#include "pch.h"

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		class GridReaderBlock final :
			public EffectBlock {
		public:
			[[nodiscard]] StringView name() const noexcept override {
				return "grid-reader";
			}

			void declare(ref<BlockBuilder> builder_) const override {
				builder_.provides(feature("gridReader"));
				const auto grid = declareLightGrid(builder_, {});
				builder_.pass("readGrid", BodyFactory {})
					.kind(PassKind::eTransfer)
					.in(slot("lighting"))
					.reads(grid.list, Access::eTransferSrc)
					.reads(grid.cells, Access::eTransferSrc)
					.reads(grid.pool, Access::eTransferSrc)
					.reads(grid.state, Access::eTransferSrc);
			}
		};
	}

	TEST(LightGrid, ShadersParse) {
		using namespace hg::engine::accel::lang::ir;

		const auto effects = makeLightGridEffects();
		for (const auto& effect : { effects.test, effects.compact, effects.grid }) {
			ASSERT_TRUE(effect != nullptr);
			ASSERT_EQ(effect->getStages().size(), 1uz);

			auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
			ASSERT_TRUE(lowered.has_value());
			auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
			const auto emitted = spirv::emit(*lowered, layout, Tier::eDev);
			for (const auto& diagnostic : emitted.diagnostics) {
				ADD_FAILURE() << diagnostic.message();
			}
			EXPECT_FALSE(emitted.words.empty());
		}
	}

	TEST(LightGrid, MemoryFollowsDensity) {
		constexpr auto qhd = math::uivec2 { 2560, 1440 };
		constexpr auto uhd = math::uivec2 { 3840, 2160 };

		EXPECT_EQ(lightGridBytes(qhd, { .density = 8 }), 58'880uLL * 24uLL);
		EXPECT_EQ(lightGridBytes(qhd, { .density = 32 }), 58'880uLL * 72uLL);
		EXPECT_EQ(lightGridBytes(uhd, { .density = 128 }), 130'560uLL * 264uLL);
	}

	TEST(LightGrid, ConfigStaysInRange) {
		const auto low = clamped({ .maxVisibleLights = 0, .density = 0 });
		EXPECT_EQ(low.maxVisibleLights, 1uL);
		EXPECT_EQ(low.density, 8uL);

		const auto high = clamped({ .maxVisibleLights = 1'000'000, .density = 1'000'000 });
		EXPECT_EQ(high.maxVisibleLights, 4096uL);
		EXPECT_EQ(high.density, 128uL);
	}

	TEST(LightGrid, ReadsTheSettings) {
		auto config = Config {};
		EXPECT_EQ(lightGridConfigOf(config).maxVisibleLights, LightGridConfig {}.maxVisibleLights);
		EXPECT_EQ(lightGridConfigOf(config).density, LightGridConfig {}.density);

		const auto& provider = config.registerProvider(make_uptr<cfg::ProjectProvider>());
		ASSERT_TRUE(config.init(cfg::RenderConfigProperty::eMaxVisibleLights, 256u, query_provider_id(provider)).has_value());
		ASSERT_TRUE(config.init(cfg::RenderConfigProperty::eLightDensity, 1000u, query_provider_id(provider)).has_value());
		EXPECT_EQ(lightGridConfigOf(config).maxVisibleLights, 256uL);
		EXPECT_EQ(lightGridConfigOf(config).density, 128uL);
	}

	TEST(LightGrid, SlicesCoverEveryDepth) {
		EXPECT_EQ(lightSliceOf(-1.F), 0uL);
		EXPECT_EQ(lightSliceOf(lightSliceNear), 0uL);
		EXPECT_EQ(lightSliceOf(lightSliceNear * 1.01F), 1uL);
		EXPECT_EQ(lightSliceOf(lightSliceFar * 100.F), lightSliceCount - 1uL);

		auto last = 0uL;
		for (auto depth = .1F; depth < 2000.F; depth *= 1.01F) {
			const auto slice = lightSliceOf(depth);
			EXPECT_GE(slice, last);
			EXPECT_LE(slice, last + 1uL);
			last = slice;
		}
		EXPECT_EQ(last, lightSliceCount - 1uL);
	}

	TEST(LightGrid, SlopesFollowTheProjection) {
		auto projection = math::mat4 { 0 };
		projection[0][0] = 2.F;
		projection[1][1] = -4.F;
		projection[2][3] = 1.F;
		const auto params = makeLightGridParams(math::mat4::make_identity(), projection, 7uL, math::uivec2 { 130, 64 }, {});

		EXPECT_FLOAT_EQ(params.slope.z, -.5F);
		EXPECT_FLOAT_EQ(130.F * params.slope.x + params.slope.z, .5F);
		EXPECT_FLOAT_EQ(params.slope.w, .25F);
		EXPECT_FLOAT_EQ(64.F * params.slope.y + params.slope.w, -.25F);
		EXPECT_EQ(params.tiles.x, 3uL);
		EXPECT_EQ(params.tiles.y, 1uL);
		EXPECT_EQ(params.poolWords, 3uL * 64uL * 16uL);
	}

	TEST(LightGridMonitor, ReportsDropsAgainOnlyWhenTheyDouble) {
		auto peaks = LightGridState {};
		EXPECT_FALSE(raiseDropPeaks(peaks, {}));
		EXPECT_TRUE(raiseDropPeaks(peaks, { .droppedCells = 1uL }));
		EXPECT_FALSE(raiseDropPeaks(peaks, { .droppedCells = 1uL }));
		EXPECT_TRUE(raiseDropPeaks(peaks, { .droppedCells = 10uL }));
		EXPECT_FALSE(raiseDropPeaks(peaks, { .droppedCells = 19uL }));
		EXPECT_TRUE(raiseDropPeaks(peaks, { .droppedVisible = 1uL, .droppedCells = 19uL }));
		EXPECT_TRUE(raiseDropPeaks(peaks, { .droppedCells = 20uL }));
	}

	TEST(LightGridBlock, RejectsMissingEffectsOrInputs) {
		constexpr auto format = vk::Format::eR16G16B16A16Sfloat;
		auto inputs = SceneInputs {};
		EXPECT_THROW((LightGridBlock { makeLightGridEffects(), nullptr, format, {} }), std::invalid_argument);
		EXPECT_THROW((LightGridBlock { LightGridEffects {}, &inputs, format, {} }), std::invalid_argument);
	}

	TEST(LightGridBlock, ReadsItsCountersBackOnRequest) {
		auto inputs = SceneInputs {};
		for (const auto readCounters : { false, true }) {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			LightGridBlock { makeLightGridEffects(), &inputs, vk::Format::eR16G16B16A16Sfloat, {}, readCounters }.declare(builder);

			EXPECT_TRUE(decl.diagnostics.empty());
			ASSERT_EQ(decl.readbacks.size(), readCounters ? 1uz : 0uz);
			if (readCounters) {
				EXPECT_EQ(decl.readbacks[0].name, "lightState");
			}
		}
	}

	TEST(LightGridBlock, DeclaresItsPassesInOrder) {
		auto inputs = SceneInputs {};
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		LightGridBlock { makeLightGridEffects(), &inputs, vk::Format::eR16G16B16A16Sfloat, {} }.declare(builder);

		for (const auto& diagnostic : decl.diagnostics) {
			ADD_FAILURE() << diagnostic.message();
		}
		ASSERT_EQ(decl.passes.size(), 5uz);
		EXPECT_EQ(decl.passes[0].name, "sceneLightsUpload");
		EXPECT_EQ(decl.passes[1].name, "lights::clear");
		EXPECT_EQ(decl.passes[2].name, "lights::test");
		EXPECT_EQ(decl.passes[3].name, "lights::compact");
		EXPECT_EQ(decl.passes[4].name, "lights::grid");
	}

	TEST(LightGridBlock, RunsBeforeTheLightingThatReadsIt) {
		auto inputs = SceneInputs {};
		auto registry = BlockRegistry {};
		// the reader first, so only the slots can put the grid ahead of it
		ASSERT_TRUE(registry.add(make_uptr<GridReaderBlock>()).has_value());
		ASSERT_TRUE(
			registry.add(make_uptr<LightGridBlock>(makeLightGridEffects(), &inputs, vk::Format::eR16G16B16A16Sfloat, LightGridConfig {}))
				.has_value()
		);

		auto graph = expand(makeSceneShape(), registry, FeatureSet { feature("gridReader"), feature("sceneLights") });
		ASSERT_TRUE(graph.has_value());
		for (const auto& diagnostic : validate(graph.value())) {
			ADD_FAILURE() << diagnostic.message();
		}
		EXPECT_EQ(graph.value().declaration.passes[order(graph.value()).back().index].name, "readGrid");
	}
}
