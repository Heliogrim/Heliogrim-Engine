#include "pch.h"

/**/

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

#include "StageInterfaces.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Cell;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene.Gpu;
import Engine.Logging;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;

namespace {
	[[nodiscard]] ResourceHandle declareBlocks(ref<BlockBuilder> builder_);
}

// The shader of cull::nodes holds this value as a literal.
static_assert(hg::engine::cell::defaultLeafSize == 256.0);

namespace hg::test {
	TEST(InstanceCull, ShaderParses) {
		using namespace hg::engine::accel::lang::ir;

		const auto effect = makeCullNodesEffect();
		ASSERT_TRUE(effect != nullptr);
		ASSERT_EQ(effect->getStages().size(), 1uz);
		auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
		ASSERT_TRUE(lowered.has_value());
		auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
		ASSERT_EQ(layout.push.size(), 1uz);
		EXPECT_EQ(layout.push[0].offset, 0u);
		EXPECT_EQ(layout.push[0].size, sizeof(GpuDrivenPush));
		const auto emitted = spirv::emit(*lowered, layout, Tier::eDev);
		for (const auto& diagnostic : emitted.diagnostics) {
			ADD_FAILURE() << diagnostic.message();
		}

		EXPECT_FALSE(emitted.words.empty());
	}

	TEST(InstanceCull, BindingsResolve) {
		auto inputs = CullInputs {};
		auto graph = ExpandedGraph {};
		auto builder = BlockBuilder { graph.declaration };
		const auto blocks = declareBlocks(builder);
		declareInstanceCull(builder, 3u, blocks, makeCullNodesEffect(), &inputs);

		auto source = StageInterfaces {};
		for (const auto& diagnostic : bind(graph, source)) {
			ADD_FAILURE() << diagnostic.message();
		}

		const auto& decl = graph.declaration;
		ASSERT_EQ(decl.passes.size(), 4uz);
		for (auto b = 0u; b < 3u; ++b) {
			auto bound = Vector<std::pair<String, String>> {};
			for (const auto& entry : decl.passes[1uz + b].resolved) {
				bound.emplace_back(entry.id, decl.resources[entry.view.handle.index].name);
			}

			std::ranges::sort(bound);

			const auto expected = Vector<std::pair<String, String>> {
				{ String { cullArgs }, String { std::format("{}{}", cullArgs, b) } },
				{ String { cullEscapedNodes }, String { cullEscapedNodes } },
				{ String { cullLeaves }, String { std::format("{}{}", cullLeaves, b) } },
				{ String { cullRoots }, String { cullRoots } },
				{ String { cullViews }, String { cullViews } },
				{ String { "sceneInstanceBlocks" }, String { "sceneInstanceBlocks" } }
			};

			EXPECT_EQ(bound, expected);
		}
	}

	TEST(InstanceCull, DeclaresThePassesAndItsBuffers) {
		for (const auto batchCount : { 1u, 3u }) {
			auto inputs = CullInputs {};
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto blocks = declareBlocks(builder);
			declareInstanceCull(builder, batchCount, blocks, makeCullNodesEffect(), &inputs);

			EXPECT_TRUE(decl.diagnostics.empty());
			ASSERT_EQ(decl.passes.size(), 1uz + batchCount);
			for (auto b = 0u; b < batchCount; ++b) {
				EXPECT_EQ(decl.passes[1uz + b].name, "cull::nodes");
				EXPECT_EQ(decl.passes[1uz + b].kind, PassKind::eCompute);
			}

			EXPECT_EQ(decl.passes[0].name, "cull::prepare");
			EXPECT_EQ(decl.passes[0].kind, PassKind::eTransfer);

			auto expected = Vector<String> {
				String { "sceneInstanceBlocks" },
				String { cullViews },
				String { cullViewRanges },
				String { cullRoots },
				String { cullEscapedNodes },
				String { cullVisibleCounts }
			};

			for (auto b = 0u; b < batchCount; ++b) {
				for (const auto prefix : { cullLeaves, cullArgs, cullVisible }) {
					expected.emplace_back(std::format("{}{}", prefix, b));
				}
			}

			ASSERT_EQ(decl.resources.size(), expected.size());
			for (auto i = 0uz; i < expected.size(); ++i) {
				EXPECT_EQ(decl.resources[i].name, expected[i]);
			}

			auto written = Vector<String> {};
			for (const auto& write : decl.passes[0].writes) {
				written.push_back(decl.resources[write.view.handle.index].name);
			}

			auto filled = Vector<String>(expected.begin() + 1, expected.begin() + 6);
			for (auto b = 0u; b < batchCount; ++b) {
				filled.emplace_back(std::format("{}{}", cullArgs, b));
			}

			EXPECT_EQ(written, filled);
		}
	}

	TEST(InstanceCull, AnswersEveryCountOfTheDeclaration) {
		auto inputs = CullInputs {};
		inputs.views.resize(2uz);
		inputs.roots.resize(3uz);
		inputs.escaped.resize(4uz);
		inputs.visibleCapacity = 5u;

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		declareInstanceCull(builder, 2u, declareBlocks(builder), nullptr, &inputs);

		auto counted = 0u;
		for (const auto& resource : decl.resources) {
			const auto& size = resource.desc.as<BufferDesc>().size;
			if (size.mode == SizeRule::Mode::eSceneCount) {
				EXPECT_GT(instanceCullCount(inputs, size.countName), 0uLL) << size.countName;
				++counted;
			}
		}

		// all but the arguments of the two batches
		EXPECT_EQ(counted, 9u);

		EXPECT_EQ(instanceCullCount(inputs, cullViews), 2uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullRoots), 3uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullEscapedNodes), 4uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullVisible), 5uLL);
		EXPECT_EQ(instanceCullCount(inputs, "unknown"), 0uLL);
	}
}

/**/

namespace {
	ResourceHandle declareBlocks(ref<BlockBuilder> builder_) {
		const auto size = SizeRule {
			.mode = SizeRule::Mode::eFixed, .bytes = 48uLL, .stride = 0u,
			.countName = {}, .capacity = 0u, .growth = 1.F
		};

		return builder_.resource("sceneInstanceBlocks", BufferDesc { .size = size }, Lifetime::eTransient);
	}
}
