#include "pch.h"

/**/

#include "StageInterfaces.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;

namespace {
	constexpr auto batches = 2u;
	constexpr auto phases = 2u;

	/** The buffers of an instance cull without its passes, then every batch and phase of the draw generation. */
	void declareDraws(ref<BlockBuilder> builder_, ref<const DrawEffects> effects_, ref<const CullInputs> inputs_);
}

namespace hg::test {
	TEST(DrawGeneration, ShadersParse) {
		using namespace hg::engine::accel::lang::ir;

		const auto effects = makeDrawEffects();
		const auto unguarded = makeDrawEffects(DrawGuard::eScatterEnd);
		for (const auto& effect : {
			effects.starts, effects.sums, effects.commands, effects.scatter, unguarded.scatter
		}) {
			ASSERT_TRUE(effect != nullptr);
			ASSERT_EQ(effect->getStages().size(), 1uz);
			auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
			ASSERT_TRUE(lowered.has_value());
			const auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
			EXPECT_LE(layout.slots.size(), 20uz);
			ASSERT_EQ(layout.push.size(), 1uz);
			EXPECT_EQ(layout.push[0].size, sizeof(GpuDrivenPush));

			// a shader that could not be optimized only leaves a warning
			for (const auto tier : { Tier::eDev, Tier::eBuild }) {
				const auto emitted = spirv::emit(*lowered, layout, tier);
				for (const auto& diagnostic : emitted.diagnostics) {
					ADD_FAILURE() << diagnostic.message();
				}

				EXPECT_FALSE(emitted.words.empty());
			}
		}
	}

	TEST(DrawGeneration, BindingsResolve) {
		const auto inputs = CullInputs {};
		auto graph = ExpandedGraph {};
		auto builder = BlockBuilder { graph.declaration };
		declareDraws(builder, makeDrawEffects(), inputs);

		auto source = StageInterfaces {};
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		const auto& decl = graph.declaration;
		ASSERT_EQ(decl.passes.size(), 1uz + 4uz * batches * phases);
		EXPECT_EQ(decl.passes[0].name, "cmd::prepare");

		for (auto i = 0u; i < batches * phases; ++i) {
			const auto batch = i / phases;
			const auto phase = i % phases;
			const auto first = 1uz + 4uz * i;
			for (auto step = 0uz; step < 3uz; ++step) {
				EXPECT_EQ(decl.passes[first + step].name, "cmd::scan");
			}

			const auto& scatter = decl.passes[first + 3uz];
			EXPECT_EQ(scatter.name, "cmd::scatter");

			auto bound = Vector<String> {};
			for (const auto& entry : scatter.resolved) {
				bound.push_back(decl.resources[entry.view.handle.index].name);
			}

			std::ranges::sort(bound);
			auto expected = Vector<String> {
				String { cullViewRanges }, String { std::format("{}{}", cullPairs, batch) }, String { drawPhases },
				String { std::format("{}{}", drawRecords, batch) }, String { std::format("{}{}", drawSlotFirsts, phase) },
				String { "sceneDrawSlots" }
			};
			std::ranges::sort(expected);
			EXPECT_EQ(bound, expected);
		}
	}

	TEST(DrawGeneration, AnswersEveryCountOfTheDeclaration) {
		auto inputs = CullInputs {};
		inputs.views.resize(2uz);
		inputs.pairCapacity = 3u;
		inputs.slotCountCapacity = 4u;
		inputs.drawBins.resize(5uz);
		inputs.groupCapacity = 6u;
		inputs.drawCountCapacity = 7u;

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		std::ignore = declareDrawBuffers(builder, batches, phases, &inputs);

		for (const auto& resource : decl.resources) {
			const auto& size = resource.desc.as<BufferDesc>().size;
			ASSERT_EQ(size.mode, SizeRule::Mode::eSceneCount) << resource.name;
			const auto count = instanceCullCount(inputs, size.countName) + drawGenerationCount(inputs, size.countName);
			EXPECT_GT(count, 0uLL) << size.countName;
		}

		EXPECT_EQ(decl.resources.size(), 2uz + batches + 6uz * phases);
		EXPECT_EQ(drawGenerationCount(inputs, drawBins), 5uLL);
		EXPECT_EQ(drawGenerationCount(inputs, drawGroupSums), 6uLL);
		EXPECT_EQ(drawGenerationCount(inputs, drawCounts), 7uLL);
		EXPECT_EQ(drawGenerationCount(inputs, "unknown"), 0uLL);
	}

	TEST(DrawGenerationDeathTest, MorePhasesThanTheMostAsserts) {
		const auto inputs = CullInputs {};
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		EXPECT_DEATH(std::ignore = declareDrawBuffers(builder, 1u, maxDrawPhases + 1u, &inputs), "");
	}
}

/**/

namespace {
	void declareDraws(ref<BlockBuilder> builder_, ref<const DrawEffects> effects_, ref<const CullInputs> inputs_) {
		const auto buffer = [&builder_](const StringView name_) {
			return builder_.resource(name_, BufferDesc { .size = fixedSize(64uLL) }, Lifetime::eTransient);
		};

		auto cull = CullOutputs {
			.ranges = buffer(cullViewRanges),
			.cursors = buffer(cullDrawCursors),
			.slotCounts = buffer(cullSlotCounts)
		};

		for (auto b = 0u; b < batches; ++b) {
			cull.pairs.push_back(buffer(std::format("{}{}", cullPairs, b)));
		}

		const auto tables = DrawTables {
			.drawSlots = buffer("sceneDrawSlots"),
			.geometrySections = buffer("geometrySections")
		};

		const auto buffers = declareDrawBuffers(builder_, batches, phases, &inputs_);
		for (auto b = 0u; b < batches; ++b) {
			for (auto p = 0u; p < phases; ++p) {
				declareDrawGeneration(builder_, b, p, cull, tables, buffers, effects_, &inputs_);
			}
		}
	}
}
