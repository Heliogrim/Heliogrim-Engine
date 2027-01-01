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

	/** The instance test of the GPU without the distances, in plain f32. */
	[[nodiscard]] bool instanceVisible(ref<const ViewRecord> view_, ref<const math::fvec3> centre_, const f32 half_);

	/** Looks along -z from `eye_`, from 1 m to 100 m. */
	[[nodiscard]] ViewDesc viewFrom(ref<const math::fvec3> eye_);

	[[nodiscard]] u32 limitOf(ref<const ViewRecord> view_, ref<const NodeList> nodes_);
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

	TEST(SceneNodes, LimitCountsSeenBlocksAndEverythingUnbounded) {
		auto s = Scene {};
		const auto ahead = s.group(3u);
		const auto behind = s.group(5u);
		for (const auto id : ahead) {
			s.put(id, { 0.F, 0.F, -20.F });
		}
		for (const auto id : behind) {
			s.put(id, { 0.F, 0.F, 20.F });
		}

		auto desc = viewFrom({});
		EXPECT_EQ(limitOf(makeViewRecord(desc), s.draw()), 3u);
		desc.radius = 10.F;
		EXPECT_EQ(limitOf(makeViewRecord(desc), s.draw()), 0u);

		// It leaves its block far behind the camera and ends up in the view.
		s.tables.markEscaped(behind[0]);
		s.put(behind[0], { 0.F, 0.F, -5.F });
		const auto view = makeViewRecord(desc);
		ASSERT_TRUE(instanceVisible(view, { 0.F, 0.F, -5.F }, 1.F));
		EXPECT_EQ(limitOf(view, s.draw()), 1u);
	}

	TEST(SceneNodes, LimitNeverRejectsWhatTheInstanceTestAccepts) {
		auto random = std::mt19937 { 7u };
		auto unit = std::uniform_real_distribution<f32> { -1.F, 1.F };
		auto accepted = 0u;
		auto rejected = 0u;
		constexpr auto infinity = std::numeric_limits<f32>::infinity();
		const auto far = math::fvec3 { 7000.F, -350.F, 4100.F };
		// At the origin only the margin of the boxes is left. The offsets follow the rounding error.
		const auto cases = std::array {
			std::tuple { far, 2e-3F, infinity },
			std::tuple { far, 2e-3F, 30.F },
			std::tuple { math::fvec3 {}, 1e-5F, infinity },
			std::tuple { math::fvec3 {}, 1e-5F, 30.F }
		};
		for (const auto& [eye, offset, radius] : cases) {

			auto desc = viewFrom(eye);
			desc.radius = radius;
			const auto view = makeViewRecord(desc);
			for (auto i = 0; i < 100'000; ++i) {
				// boxes that touch a plane or the sphere to within a few ulps
				const auto half = 1.F + unit(random) * .5F;
				const auto at = math::fvec3 { unit(random) * 40.F, unit(random) * 40.F, -50.F + unit(random) * 48.F };
				const auto& plane = view.frustum[static_cast<size_t>(i % 6)];
				const auto reach = (std::abs(plane.x) + std::abs(plane.y) + std::abs(plane.z)) * half;
				const auto distance = plane.x * at.x + plane.y * at.y + plane.z * at.z + plane.w;
				const auto shift = distance + reach + unit(random) * offset;
				const auto centre = math::fvec3 {
					eye.x + at.x - plane.x * shift, eye.y + at.y - plane.y * shift, eye.z + at.z - plane.z * shift
				};

				auto nodes = NodeList {};
				// `instanceLimits` tests eight blocks at a time, each place needs the margin
				nodes.statics.resize(
					8uz,
					StaticNode {
						.bounds = {
							.min = { centre.x - half, centre.y - half, centre.z - half },
							.max = { centre.x + half, centre.y + half, centre.z + half }
						},
						.count = 1u
					}
				);
				if (instanceVisible(view, centre, half)) {
					++accepted;
					ASSERT_EQ(limitOf(view, nodes), 8u) << "box " << i;

				} else {
					rejected += limitOf(view, nodes) == 0u ? 1u : 0u;
				}
			}
		}
		EXPECT_GT(accepted, 1000u);
		EXPECT_GT(rejected, 1000u);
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

	TEST(SceneNodes, LimitsOfManyBlocksAndViewsAddUp) {
		auto random = std::mt19937 { 3u };
		auto unit = std::uniform_real_distribution<f32> { -1.F, 1.F };
		auto views = Vector<ViewRecord> {};
		for (const auto radius : { std::numeric_limits<f32>::infinity(), 30.F, 5.F }) {
			auto desc = viewFrom({ radius == 5.F ? 20.F : 0.F, 0.F, 0.F });
			desc.radius = radius;
			views.push_back(makeViewRecord(desc));
		}

		auto nodes = NodeList {};
		auto expected = Vector<u32>(views.size(), 0u);
		auto expectedDraws = Vector<DrawCounts>(views.size());
		// every length of the last group of blocks
		for (auto i = 0u; i < 100u; ++i) {
			const auto at = math::fvec3 { unit(random) * 60.F, unit(random) * 60.F, unit(random) * 60.F };
			const auto half = math::fvec3 { 2.F };
			const auto node = StaticNode {
				.bounds = { .min = at - half, .max = at + half },
				.count = 1u + i,
				.draws = { 1uLL << 33u, i }
			};
			auto single = NodeList {};
			single.statics.push_back(node);
			nodes.statics.push_back(node);
			for (auto [sum, draws, view] : std::views::zip(expected, expectedDraws, views)) {
				const auto limit = limitOf(view, single);
				sum += limit;
				draws += limit > 0u ? node.draws : DrawCounts {};
			}
			ASSERT_EQ(instanceLimits(views, nodes), expected) << i;
			ASSERT_EQ(drawLimits(views, nodes), expectedDraws) << i;
		}
		EXPECT_GT(std::ranges::min(expected), 0u);
		EXPECT_LT(std::ranges::max(expected), 5050u);

		nodes.unbounded = 9u;
		EXPECT_EQ(instanceLimits(views, nodes)[0], expected[0] + 9u);

		nodes.unboundedDraws = { .pairs = 4u, .items = 6u };
		expectedDraws[0] += nodes.unboundedDraws;
		EXPECT_EQ(drawLimits(views, nodes)[0], expectedDraws[0]);
	}

	TEST(SceneNodes, LimitSkipsAnEmptyBoxAndKeepsAnInfiniteOne) {
		constexpr auto infinity = std::numeric_limits<f32>::infinity();
		const auto view = makeViewRecord(viewFrom({}));
		auto nodes = NodeList {};
		nodes.statics.push_back(StaticNode { .bounds = {}, .count = 3u });
		EXPECT_EQ(limitOf(view, nodes), 0u);

		nodes.statics.push_back(
			StaticNode { .bounds = { .min = math::fvec3 { -infinity }, .max = math::fvec3 { infinity } }, .count = 5u }
		);
		EXPECT_EQ(limitOf(view, nodes), 5u);

		// a NaN transform leaves its axis empty
		nodes.statics.push_back(
			StaticNode { .bounds = { .min = { infinity, -1.F, -6.F }, .max = { -infinity, 1.F, -4.F } }, .count = 7u }
		);
		EXPECT_EQ(limitOf(view, nodes), 12u);
	}

	TEST(SceneNodes, ShrunkHostBoxIsAViolation) {
		auto s = Scene {};
		s.put(s.group(1u)[0], {});
		auto nodes = s.draw();
		auto blocks = Vector<InstanceBlock> { InstanceBlock { .min = math::fvec3 { -1.F }, .max = math::fvec3 { 1.F } } };
		EXPECT_EQ(boundViolations(nodes, blocks), 0u);

		// a block missing in the table is one too
		EXPECT_EQ(boundViolations(nodes, {}), 1u);
		nodes.statics[0].bounds.max.y = .5F;
		EXPECT_EQ(boundViolations(nodes, blocks), 1u);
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

	bool instanceVisible(ref<const ViewRecord> view_, ref<const math::fvec3> centre_, const f32 half_) {
		const auto centre = cameraRelative({}, centre_, {}, view_.current.cameraOffset, 128.F);
		for (const auto& plane : view_.frustum) {
			const auto reach = (std::abs(plane.x) + std::abs(plane.y) + std::abs(plane.z)) * half_;
			if (plane.x * centre.x + plane.y * centre.y + plane.z * centre.z + plane.w + reach < 0.F) {
				return false;
			}
		}

		const auto outside = [&](const f32 offset_) { return std::max(std::abs(offset_) - half_, 0.F); };
		const auto away = math::fvec3 {
			outside(centre.x - view_.sphere.x), outside(centre.y - view_.sphere.y), outside(centre.z - view_.sphere.z)
		};
		return away.dot(away) <= view_.sphere.w * view_.sphere.w;
	}

	ViewDesc viewFrom(ref<const math::fvec3> eye_) {
		auto desc = ViewDesc {};
		desc.view = math::lookAt(eye_, eye_ + math::fvec3 { 0.F, 0.F, -1.F }, math::fvec3 { 0.F, 1.F, 0.F });
		desc.projection = math::perspective(math::pih_f, 1.F, 1.F, 100.F);
		desc.extent = { 1024.F, 1024.F };
		return desc;
	}

	u32 limitOf(ref<const ViewRecord> view_, ref<const NodeList> nodes_) {
		return instanceLimits(std::span { &view_, 1uz }, nodes_)[0];
	}
}
