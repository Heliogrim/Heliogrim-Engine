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
	[[nodiscard]] CullSceneTables declareTables(ref<BlockBuilder> builder_);

	constexpr auto tableNames = std::array {
		"sceneInstanceBlocks", "sceneInstanceTransform", "sceneInstanceRefs", "sceneEscapedInstances",
		"geometryEntries", "geometrySections", "geometryCullClasses", "sceneCullClasses", "sceneSlotIndex", "sceneSlotBins"
	};
}

// The shader of cull::nodes holds this value as a literal.
static_assert(hg::engine::cell::defaultLeafSize == 256.0);

namespace hg::test {
	TEST(InstanceCull, ShaderParses) {
		using namespace hg::engine::accel::lang::ir;

		for (const auto& effect : {
			makeCullNodesEffect(), makeCullInstancesEffect(), makeCullInstancesEffect(CullChecks::eCount),
			makeCullInstancesEffect(CullChecks::eNone, DrawGuard::eItemsBeforeRank)
		}) {
			ASSERT_TRUE(effect != nullptr);
			ASSERT_EQ(effect->getStages().size(), 1uz);
			auto lowered = lowerReferences(*effect->getStages()[0]->getIntermediate()->ir);
			ASSERT_TRUE(lowered.has_value());
			auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
			EXPECT_LE(layout.slots.size(), 20uz);
			ASSERT_EQ(layout.push.size(), 1uz);
			EXPECT_EQ(layout.push[0].offset, 0u);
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

	TEST(InstanceCull, BindingsResolve) {
		for (const auto checks : { CullChecks::eNone, CullChecks::eCount }) {
			auto inputs = CullInputs {};
			auto graph = ExpandedGraph {};
			auto builder = BlockBuilder { graph.declaration };
			const auto tables = declareTables(builder);
			declareInstanceCull(
				builder, 3u, tables, makeCullNodesEffect(), makeCullInstancesEffect(checks), &inputs, checks
			);

			auto source = StageInterfaces {};
			for (const auto& diagnostic : bind(graph, source)) {
				ADD_FAILURE() << diagnostic.message();
			}

			const auto& decl = graph.declaration;
			ASSERT_EQ(decl.passes.size(), 7uz);
			const auto boundOf = [&decl](const size_t pass_) {
				auto bound = Vector<std::pair<String, String>> {};
				for (const auto& entry : decl.passes[pass_].resolved) {
					bound.emplace_back(entry.id, decl.resources[entry.view.handle.index].name);
				}

				std::ranges::sort(bound);
				return bound;
			};

			const auto same = [](const StringView name_) { return std::pair { String { name_ }, String { name_ } }; };

			for (auto b = 0u; b < 3u; ++b) {
				const auto indexed = [&same, b](const StringView name_) {
					return std::pair { same(name_).first, String { std::format("{}{}", name_, b) } };
				};

				auto nodes = Vector<std::pair<String, String>> {
					indexed(cullArgs), indexed(cullLeaves), same(cullEscapedNodes), same(cullRoots), same(cullViews),
					same("sceneInstanceBlocks")
				};

				std::ranges::sort(nodes);
				EXPECT_EQ(boundOf(1uz + 2uz * b), nodes);

				auto instances = Vector<std::pair<String, String>> {
					indexed(cullArgs), indexed(cullLeaves), indexed(cullPairs), same(cullEscapedNodes), same(cullViews),
					same(cullViewRanges), same(cullDrawCursors), same(cullSlotCounts)
				};

				for (const auto name : tableNames) {
					instances.push_back(same(name));
				}

				if (checks == CullChecks::eCount) {
					instances.push_back(same(cullCounters));
					instances.push_back(same(cullSeen));
				}

				std::ranges::sort(instances);
				EXPECT_EQ(boundOf(2uz + 2uz * b), instances);
			}
		}
	}

	TEST(InstanceCull, CountRuleSizesByTheSceneCountWithAFloor) {
		const auto expected = SizeRule {
			.mode = SizeRule::Mode::eSceneCount,
			.bytes = 0uLL,
			.stride = 16uLL,
			.countName = "pairs",
			.capacity = 64uLL,
			.growth = 2.F
		};
		EXPECT_EQ(cullCountRule(16uLL, "pairs", 64uLL), expected);
	}

	TEST(InstanceCull, ReadsTheArgumentsAsIndirectAndStorageAfterTheNodes) {
		auto inputs = CullInputs {};
		auto graph = ExpandedGraph {};
		auto builder = BlockBuilder { graph.declaration };
		declareInstanceCull(builder, 1u, declareTables(builder), nullptr, nullptr, &inputs);
		graph.live.assign(graph.declaration.passes.size(), true);

		const auto barriers = deriveBarriers(order(graph), graph);
		ASSERT_EQ(barriers.beforePass.size(), 3uz);

		const auto args = std::ranges::find(
			graph.declaration.resources,
			String { std::format("{}0", cullArgs) },
			&DeclaredResource::name
		);
		const auto index = static_cast<u32>(args - graph.declaration.resources.begin());

		auto found = 0u;
		for (const auto& barrier : barriers.beforePass[2uz].buffers) {
			if (barrier.view.handle.index != index) {
				continue;
			}

			++found;
			EXPECT_EQ(barrier.srcStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_EQ(
				barrier.dstStage,
				vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eDrawIndirect
			);
			EXPECT_EQ(
				barrier.dstAccess,
				vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eIndirectCommandRead
			);
		}

		EXPECT_EQ(found, 1u);
	}

	TEST(InstanceCull, DeclaresThePassesAndItsBuffers) {
		for (const auto [batchCount, checks] : {
			std::pair { 1u, CullChecks::eNone }, std::pair { 3u, CullChecks::eNone },
			std::pair { 1u, CullChecks::eCount }, std::pair { 3u, CullChecks::eCount }
		}) {
			const auto counted = checks == CullChecks::eCount;
			auto inputs = CullInputs {};
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto tables = declareTables(builder);
			declareInstanceCull(
				builder, batchCount, tables, makeCullNodesEffect(), makeCullInstancesEffect(checks), &inputs, checks
			);

			EXPECT_TRUE(decl.diagnostics.empty());
			ASSERT_EQ(decl.passes.size(), 1uz + 2uz * batchCount);
			for (auto b = 0u; b < batchCount; ++b) {
				EXPECT_EQ(decl.passes[1uz + 2uz * b].name, "cull::nodes");
				EXPECT_EQ(decl.passes[1uz + 2uz * b].kind, PassKind::eCompute);
				EXPECT_EQ(decl.passes[2uz + 2uz * b].name, "cull::instances");
				EXPECT_EQ(decl.passes[2uz + 2uz * b].kind, PassKind::eCompute);
			}

			EXPECT_EQ(decl.passes[0].name, "cull::prepare");
			EXPECT_EQ(decl.passes[0].kind, PassKind::eTransfer);

			auto expected = Vector<String> {
				String { cullViews },
				String { cullViewRanges },
				String { cullRoots },
				String { cullEscapedNodes },
				String { cullDrawCursors },
				String { cullSlotCounts }
			};

			expected.insert(expected.begin(), tableNames.begin(), tableNames.end());
			if (counted) {
				expected.emplace_back(cullCounters);
				expected.emplace_back(cullSeen);
			}

			for (auto b = 0u; b < batchCount; ++b) {
				for (const auto prefix : { cullLeaves, cullArgs, cullPairs }) {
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

			auto filled = Vector<String>(expected.begin() + tableNames.size(), expected.begin() + tableNames.size() + 6);
			for (auto b = 0u; b < batchCount; ++b) {
				filled.emplace_back(std::format("{}{}", cullArgs, b));
			}

			if (counted) {
				filled.emplace_back(cullCounters);
				filled.emplace_back(cullSeen);
			}

			EXPECT_EQ(written, filled);
		}
	}

	TEST(InstanceCull, AnswersEveryCountOfTheDeclaration) {
		auto inputs = CullInputs {};
		inputs.views.resize(2uz);
		inputs.roots.resize(3uz);
		inputs.escaped.resize(4uz);
		inputs.pairCapacity = 5u;
		inputs.slotCountCapacity = 6u;
		inputs.instanceCount = 33u;

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		declareInstanceCull(builder, 2u, declareTables(builder), nullptr, nullptr, &inputs, CullChecks::eCount);

		auto counted = 0u;
		for (const auto& resource : decl.resources) {
			const auto& size = resource.desc.as<BufferDesc>().size;
			if (size.mode == SizeRule::Mode::eSceneCount) {
				EXPECT_GT(instanceCullCount(inputs, size.countName), 0uLL) << size.countName;
				++counted;
			}
		}

		// all but the arguments of the two batches
		EXPECT_EQ(counted, 12u);

		EXPECT_EQ(instanceCullCount(inputs, cullViews), 2uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullRoots), 3uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullEscapedNodes), 4uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullPairs), 5uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullSlotCounts), 6uLL);
		EXPECT_EQ(instanceCullCount(inputs, cullCounters), 2uLL);
		// two words of 32 slots for each of the two views
		EXPECT_EQ(instanceCullCount(inputs, cullSeen), 4uLL);
		EXPECT_EQ(instanceCullCount(inputs, "unknown"), 0uLL);
	}
}

/**/

namespace {
	CullSceneTables declareTables(ref<BlockBuilder> builder_) {
		auto handles = std::array<ResourceHandle, tableNames.size()> {};
		for (auto i = 0uz; i < tableNames.size(); ++i) {
			handles[i] = builder_.resource(tableNames[i], BufferDesc { .size = fixedSize(48uLL) }, Lifetime::eTransient);
		}

		return CullSceneTables {
			.blocks = handles[0], .transforms = handles[1], .refs = handles[2], .escapedInstances = handles[3],
			.geometryEntries = handles[4], .geometrySections = handles[5], .geometryClasses = handles[6],
			.cullClasses = handles[7], .slotIndex = handles[8], .slotBins = handles[9]
		};
	}
}
