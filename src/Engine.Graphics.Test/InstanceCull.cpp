#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;

namespace hg::test {
	TEST(InstanceCull, DeclaresThePreparePassAndItsBuffers) {
		for (const auto batchCount : { 1u, 3u }) {
			auto inputs = CullInputs {};
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			declareInstanceCull(builder, batchCount, &inputs);

			EXPECT_TRUE(decl.diagnostics.empty());
			ASSERT_EQ(decl.passes.size(), 1uz);
			EXPECT_EQ(decl.passes[0].name, "cull::prepare");
			EXPECT_EQ(decl.passes[0].kind, PassKind::eTransfer);

			auto expected = Vector<String> {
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

			auto filled = Vector<String>(expected.begin(), expected.begin() + 5);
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
		declareInstanceCull(builder, 2u, &inputs);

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
