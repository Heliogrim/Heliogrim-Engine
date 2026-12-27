#include "pch.h"

/**/

#include "TestScene.hpp"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.Scene.Gpu;
import glm;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::engine::render::graph;

namespace {
	struct Scene :
		public test::TestScene {
	public:
		using TestScene::TestScene;

	public:
		/** Draws one frame and returns its nodes. */
		NodeList draw();
	};
}

namespace hg::test {
	TEST(SceneNodes, EveryKindOfNodeIsListed) {
		auto s = Scene {};
		const auto dynamic = s.tables.allocateDynamic();
		ASSERT_TRUE(dynamic.has_value());
		s.put(*dynamic, {});
		const auto ids = s.group(300u);
		for (const auto id : ids) {
			s.put(id, {});
		}
		for (const auto id : std::span { ids }.first(257uz)) {
			s.tables.markEscaped(id);
		}

		const auto nodes = s.draw();
		// block 0 is the dynamic one and comes last
		EXPECT_EQ(nodes.blocks, (Vector<u32> { 1u, 2u, 0u }));
		ASSERT_EQ(nodes.statics.size(), 2uz);
		EXPECT_EQ(nodes.statics[0].count + nodes.statics[1].count, 300u);
		EXPECT_EQ(nodes.unbounded, 1u + 257u);

		ASSERT_EQ(nodes.escaped.size(), 2uz);
		EXPECT_EQ(nodes.escaped[0].first, 0u);
		EXPECT_EQ(nodes.escaped[0].count & 0x1FFu, 256u);
		EXPECT_EQ(nodes.escaped[1].first, 256u);
		EXPECT_EQ(nodes.escaped[1].count & 0x1FFu, 1u);
		constexpr auto flags = static_cast<u32>(BlockFlag::eNoBlockCull) | static_cast<u32>(BlockFlag::eIndirect) |
			static_cast<u32>(BlockFlag::eEscapedList);
		EXPECT_EQ(nodes.escaped[1].flags & 0xFFFFu, flags);
		EXPECT_EQ(glm::unpackHalf2x16(nodes.escaped[1].flags >> 16u).x, std::numeric_limits<f32>::infinity());
	}

	TEST(SceneNodes, BlockWithDeferredInstancesIsListed) {
		auto s = Scene { GpuSceneBudget { .maximumInstances = 4096u, .uploadBytesPerFrame = 1uLL } };
		for (const auto id : s.group(300u)) {
			s.put(id, {});
		}

		EXPECT_EQ(s.draw().blocks, (Vector<u32> { 0u, 1u }));
	}

	TEST(SceneNodes, FreedGroupLeavesTheListAndItsBlockForgetsTheBounds) {
		auto s = Scene { GpuSceneBudget { .maximumInstances = 4096u, .uploadBytesPerFrame = 1uLL } };
		auto large = Opt<GroupId> {};
		auto small = Opt<GroupId> {};
		const auto fill = [&](const f32 x_) {
			for (const auto id : s.group(256u)) {
				s.put(id, { x_, 0.F, 0.F });
			}
			large = s.lastGroup;
			s.put(s.group(1u)[0], { x_, 0.F, 0.F });
			small = s.lastGroup;
		};
		fill(0.F);
		std::ignore = s.draw();
		EXPECT_EQ(s.draw().blocks, (Vector<u32> { 0u, 1u }));

		s.tables.freeGroup(*large);
		s.tables.freeGroup(*small);
		EXPECT_TRUE(s.draw().blocks.empty());
		s.queue->drain();

		// The same two blocks again; the instance of the small one is deferred.
		fill(50.F);
		const auto nodes = s.draw();
		ASSERT_EQ(nodes.blocks, (Vector<u32> { 0u, 1u }));
		EXPECT_GT(nodes.statics[1].bounds.min.x, 40.F);
	}

	TEST(SceneNodes, RequeuedBatchLeavesNoNodesToASkippedOne) {
		auto s = Scene {};
		s.put(s.group(1u)[0], {});
		EXPECT_EQ(s.draw().blocks.size(), 1uz);
		requeueSceneTables(s.tables, s.geometry, takeSceneTables(s.tables, s.geometry));

		auto inputs = takeSceneTables(s.tables, s.geometry);
		s.tables.withhold(inputs.scene);
		EXPECT_TRUE(inputs.scene.nodes.blocks.empty());
		requeueSceneTables(s.tables, s.geometry, std::move(inputs));
		EXPECT_EQ(s.draw().blocks.size(), 1uz);
	}

	TEST(SceneNodes, NeverWrittenMemberDoesNotHideItsBlock) {
		auto s = Scene {};
		const auto ids = s.group(3u);
		s.put(ids[0], {});
		s.put(ids[1], { 5.F, 0.F, 0.F });

		const auto nodes = s.draw();
		EXPECT_EQ(nodes.blocks, Vector<u32> { 0u });
		EXPECT_GT(s.tables.boundsOf(0u)->max.x, 5.F);
	}
}

/**/

namespace {
	NodeList Scene::draw() {
		auto inputs = takeSceneTables(tables, geometry);
		auto nodes = inputs.scene.nodes;
		inputs.scattered = true;
		inputs.bounded = true;
		EXPECT_TRUE(acceptSceneTables(tables, geometry, std::move(inputs)));
		return nodes;
	}
}
