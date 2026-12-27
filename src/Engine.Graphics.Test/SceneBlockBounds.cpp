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
		/** Takes both tables, accepts them and returns the blocks named for the bounds pass. */
		Vector<u32> draw();
	};

	void expectContains(ref<const BlockBounds> bounds_, ref<const math::fvec3> min_, ref<const math::fvec3> max_);

	constexpr auto starved = GpuSceneBudget { .maximumInstances = 4096u, .uploadBytesPerFrame = 1uLL };
}

namespace hg::test {
	TEST(SceneBlockBounds, StaticBlockIsNamedOnceAndHoldsItsInstances) {
		auto s = Scene {};
		const auto ids = s.group(2u);
		s.put(ids[0], { 10.F, 0.F, 0.F });
		s.put(ids[1], { -5.F, 2.F, 7.F });

		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
		const auto bounds = s.tables.boundsOf(0u);
		ASSERT_TRUE(bounds.has_value());
		expectContains(*bounds, { -6.F, -1.F, -1.F }, { 11.F, 3.F, 8.F });

		EXPECT_TRUE(s.draw().empty());
	}

	TEST(SceneBlockBounds, RotatedAndScaledInstanceStaysInside) {
		auto s = Scene {};
		const auto ids = s.group(1u);
		const auto diagonal = std::sqrt(.5F) * 2.F;
		s.tables.write(
			ids[0],
			InstanceTransform {
				.row0 = { diagonal, -diagonal, 0.F, 1.F },
				.row1 = { diagonal, diagonal, 0.F, 0.F },
				.row2 = { 0.F, 0.F, 3.F, 0.F }
			},
			InstanceRefs { .geometry = s.cube }
		);

		static_cast<void>(s.draw());
		const auto bounds = s.tables.boundsOf(0u);
		ASSERT_TRUE(bounds.has_value());
		const auto extent = 2.F * std::sqrt(2.F);
		expectContains(*bounds, { 1.F - extent, -extent, -3.F }, { 1.F + extent, extent, 3.F });
	}

	TEST(SceneBlockBounds, DynamicBlockIsNeverNamed) {
		auto s = Scene {};
		const auto id = s.tables.allocateDynamic();
		ASSERT_TRUE(id.has_value());
		s.put(*id, {});

		EXPECT_TRUE(s.draw().empty());
		EXPECT_FALSE(s.tables.boundsOf(0u).has_value());
	}

	TEST(SceneBlockBounds, EscapedInstanceLeavesTheBounds) {
		auto s = Scene {};
		const auto ids = s.group(2u);
		s.put(ids[0], {});
		s.put(ids[1], { 100.F, 0.F, 0.F });
		static_cast<void>(s.draw());

		s.tables.markEscaped(ids[1]);
		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
		const auto bounds = s.tables.boundsOf(0u);
		ASSERT_TRUE(bounds.has_value());
		EXPECT_LT(bounds->max.x, 2.F);
	}

	TEST(SceneBlockBounds, FreedInstanceLeavesTheBounds) {
		auto s = Scene {};
		const auto ids = s.group(2u);
		s.put(ids[0], {});
		s.put(ids[1], { 100.F, 0.F, 0.F });
		static_cast<void>(s.draw());

		s.tables.free(ids[1]);
		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
		EXPECT_LT(s.tables.boundsOf(0u)->max.x, 2.F);
	}

	TEST(SceneBlockBounds, BlockWithDeferredInstancesIsNamedUntilTheyLand) {
		auto s = Scene { starved };
		const auto ids = s.group(300u);
		for (const auto id : ids) {
			s.put(id, {});
		}

		// A take sends 256 new instances: the first block lands, the second one has some left.
		EXPECT_EQ(s.draw(), (Vector<u32> { 0u, 1u }));
		EXPECT_EQ(s.draw(), Vector<u32> { 1u });
		EXPECT_TRUE(s.draw().empty());
	}

	TEST(SceneBlockBounds, MoveBesideADeferredInstanceReachesTheBounds) {
		auto s = Scene { starved };
		const auto fillers = s.group(256u);
		const auto pair = s.group(2u);
		s.put(pair[0], {});
		EXPECT_EQ(s.draw(), (Vector<u32> { 0u, 1u }));

		for (const auto id : fillers) {
			s.put(id, {});
		}
		s.put(pair[1], {});
		s.put(pair[0], { 50.F, 0.F, 0.F });
		std::ignore = s.draw();
		EXPECT_GT(s.tables.boundsOf(1u)->max.x, 50.F);
		// the deferred one landed now
		EXPECT_EQ(s.draw(), Vector<u32> { 1u });
	}

	TEST(SceneBlockBounds, NeverWrittenInstanceIsOutsideTheBounds) {
		auto s = Scene {};
		s.put(s.group(3u)[0], { 5000.F, 0.F, 0.F });
		std::ignore = s.draw();
		EXPECT_GT(s.tables.boundsOf(0u)->min.x, 4000.F);
	}

	TEST(SceneBlockBounds, WithheldBatchKeepsTheOldBounds) {
		auto s = Scene {};
		const auto ids = s.group(1u);
		s.put(ids[0], {});
		static_cast<void>(s.draw());

		s.put(ids[0], { 50.F, 0.F, 0.F });
		auto inputs = takeSceneTables(s.tables, s.geometry);
		EXPECT_EQ(inputs.scene.bounds, Vector<u32> { 0u });
		s.tables.withhold(inputs.scene);
		EXPECT_TRUE(inputs.scene.bounds.empty());
		// the GPU keeps the old box as well
		ASSERT_EQ(inputs.scene.nodes.blocks, Vector<u32> { 0u });
		EXPECT_LT(inputs.scene.nodes.statics[0].bounds.max.x, 2.F);
		inputs.scattered = true;
		ASSERT_TRUE(acceptSceneTables(s.tables, s.geometry, std::move(inputs)));
		EXPECT_LT(s.tables.boundsOf(0u)->max.x, 2.F);

		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
		EXPECT_GT(s.tables.boundsOf(0u)->max.x, 50.F);
	}

	TEST(SceneBlockBounds, SkippedBoundsPassIsRequeued) {
		auto s = Scene {};
		const auto ids = s.group(1u);
		s.put(ids[0], {});

		auto inputs = takeSceneTables(s.tables, s.geometry);
		inputs.scattered = true;
		EXPECT_FALSE(acceptSceneTables(s.tables, s.geometry, std::move(inputs)));
		EXPECT_FALSE(s.tables.boundsOf(0u).has_value());

		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
	}

	TEST(SceneBlockBounds, RequeuedBatchHasNoBoundsUntilTheNextTake) {
		auto s = Scene {};
		const auto ids = s.group(1u);
		s.put(ids[0], {});
		static_cast<void>(s.draw());

		s.put(ids[0], { 50.F, 0.F, 0.F });
		requeueSceneTables(s.tables, s.geometry, takeSceneTables(s.tables, s.geometry));
		EXPECT_FALSE(s.tables.boundsOf(0u).has_value());

		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
		EXPECT_TRUE(s.tables.boundsOf(0u).has_value());
	}

	TEST(SceneBlockBounds, ClassChangeNamesEveryStaticBlockInTheSameTake) {
		auto s = Scene {};
		for (auto i = 0u; i < 2u; ++i) {
			const auto ids = s.group(1u);
			s.put(ids[0], {});
		}
		EXPECT_EQ(s.draw(), (Vector<u32> { 0u, 1u }));
		EXPECT_TRUE(s.draw().empty());

		ASSERT_TRUE(s.tables.setCullClass(3u, CullClass { .maxDistance = 100.F }));
		EXPECT_EQ(s.draw(), (Vector<u32> { 0u, 1u }));
		EXPECT_TRUE(s.draw().empty());

		ASSERT_TRUE(s.geometry.setCullClass(s.cube, 3u));
		EXPECT_EQ(s.draw(), (Vector<u32> { 0u, 1u }));
		EXPECT_TRUE(s.draw().empty());
	}

	TEST(SceneBlockBounds, GeometryClassChangeReachesEveryScene) {
		auto s = Scene {};
		auto other = GpuSceneTables { s.queue, {}, {} };
		const auto ids = s.group(1u);
		s.put(ids[0], {});
		static_cast<void>(s.draw());

		// The other scene of the device takes the class first.
		ASSERT_TRUE(s.geometry.setCullClass(s.cube, 3u));
		auto inputs = takeSceneTables(other, s.geometry);
		inputs.scattered = true;
		ASSERT_TRUE(acceptSceneTables(other, s.geometry, std::move(inputs)));

		EXPECT_EQ(s.draw(), Vector<u32> { 0u });
	}

	TEST(SceneBlockBounds, ClassSentWithoutGeometryIsRefreshedByTheNextTake) {
		auto s = Scene {};
		s.put(s.group(1u)[0], {});
		std::ignore = s.draw();

		ASSERT_TRUE(s.tables.setCullClass(7u, CullClass { .maxDistance = 50.F }));
		s.tables.accept(s.tables.takeUploads());

		auto uploads = s.tables.takeUploads(s.geometry);
		EXPECT_TRUE(uploads.bounds.empty());
		s.tables.refreshBounds(uploads, s.geometry);
		EXPECT_EQ(uploads.bounds, Vector<u32> { 0u });
		s.tables.accept(std::move(uploads));
		EXPECT_TRUE(s.draw().empty());
	}
}

/**/

namespace {
	Vector<u32> Scene::draw() {
		auto inputs = takeSceneTables(tables, geometry);
		const auto named = inputs.scene.bounds;
		inputs.scattered = true;
		inputs.bounded = true;
		EXPECT_TRUE(acceptSceneTables(tables, geometry, std::move(inputs)));
		return named;
	}

	void expectContains(ref<const BlockBounds> bounds_, ref<const math::fvec3> min_, ref<const math::fvec3> max_) {
		constexpr auto slack = 1e-3F;
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			EXPECT_LE(bounds_.min[axis], min_[axis]);
			EXPECT_GE(bounds_.min[axis], min_[axis] - slack);
			EXPECT_GE(bounds_.max[axis], max_[axis]);
			EXPECT_LE(bounds_.max[axis], max_[axis] + slack);
		}
	}
}
