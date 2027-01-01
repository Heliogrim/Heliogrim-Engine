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
	constexpr auto cubeDraws = DrawCounts { .pairs = 1u, .items = 1u };
	constexpr auto partsDraws = DrawCounts { .pairs = 3u, .items = 4u };

	struct Scene :
		public test::TestScene {
	public:
		Scene();

	public:
		// Three sections: one item partly filled, one full, one triangle more than an item.
		GeometryId parts;

	public:
		/** Draws one frame and returns its nodes. */
		NodeList draw();

		/** An accepted upload without the geometry tables. */
		void drawWithoutGeometry();

		[[nodiscard]] InstanceId dynamic(const GeometryId geometry_);
	};
}

namespace hg::test {
	TEST(SceneDrawCounts, ItemsRoundUpPerSection) {
		EXPECT_EQ(itemsOf(0u), 0u);
		EXPECT_EQ(itemsOf(3u), 1u);
		EXPECT_EQ(itemsOf(384u), 1u);
		EXPECT_EQ(itemsOf(387u), 2u);
		EXPECT_EQ(itemsOf(0xFFFFFFFFu), 11'184'811u);
	}

	TEST(SceneDrawCounts, BlocksAndLooseInstancesCountApart) {
		auto s = Scene {};
		const auto ids = s.group(2u);
		s.put(ids[0], {}, s.parts);
		s.put(ids[1], {});
		std::ignore = s.dynamic(s.parts);

		const auto nodes = s.draw();
		ASSERT_EQ(nodes.statics.size(), 1uz);
		EXPECT_EQ(nodes.statics[0].draws, (DrawCounts { 4u, 5u }));
		EXPECT_EQ(nodes.unboundedDraws, partsDraws);
	}

	TEST(SceneDrawCounts, InstancesWithoutLayersOrWritesCountNothing) {
		auto s = Scene {};
		std::ignore = s.group(1u);
		ASSERT_TRUE(s.tables.allocateDynamic().has_value());
		const auto hidden = s.dynamic(s.parts);
		s.tables.write(hidden, {}, InstanceRefs { .geometry = s.parts, .layerMask = 0u });

		const auto nodes = s.draw();
		ASSERT_EQ(nodes.statics.size(), 1uz);
		EXPECT_EQ(nodes.statics[0].draws, DrawCounts {});
		EXPECT_EQ(nodes.unboundedDraws, DrawCounts {});
	}

	TEST(SceneDrawCounts, SwappedGeometryReplacesTheOldCount) {
		auto s = Scene {};
		const auto fixed = s.group(1u)[0];
		s.put(fixed, {}, s.parts);
		const auto moving = s.dynamic(s.parts);
		std::ignore = s.draw();

		s.put(fixed, {});
		s.put(moving, {});
		const auto nodes = s.draw();
		EXPECT_EQ(nodes.statics[0].draws, cubeDraws);
		EXPECT_EQ(nodes.unboundedDraws, cubeDraws);
	}

	TEST(SceneDrawCounts, ReusedSlotDropsTheCountOfItsLastOwner) {
		auto s = Scene {};
		const auto first = s.dynamic(s.parts);
		EXPECT_EQ(s.draw().unboundedDraws, partsDraws);

		s.tables.free(first);
		s.queue->drain();
		const auto second = s.dynamic(s.cube);
		ASSERT_EQ(second.index, first.index);
		EXPECT_EQ(s.draw().unboundedDraws, cubeDraws);

		s.tables.free(second);
		EXPECT_EQ(s.draw().unboundedDraws, DrawCounts {});
	}

	TEST(SceneDrawCounts, EscapedInstanceMovesItsCount) {
		auto s = Scene {};
		const auto ids = s.group(2u);
		for (const auto id : ids) {
			s.put(id, {}, s.parts);
		}
		std::ignore = s.draw();

		s.tables.markEscaped(ids[0]);
		const auto nodes = s.draw();
		EXPECT_EQ(nodes.statics[0].draws, partsDraws);
		EXPECT_EQ(nodes.unboundedDraws, partsDraws);

		s.tables.free(ids[0]);
		EXPECT_EQ(s.draw().unboundedDraws, DrawCounts {});
	}

	TEST(SceneDrawCounts, UploadWithoutGeometryIsCountedByTheNextOneWith) {
		auto s = Scene {};
		const auto id = s.dynamic(s.parts);
		s.drawWithoutGeometry();
		EXPECT_EQ(s.draw().unboundedDraws, partsDraws);

		s.put(id, {});
		s.drawWithoutGeometry();
		s.drawWithoutGeometry();
		EXPECT_EQ(s.draw().unboundedDraws, cubeDraws);
	}

	TEST(SceneDrawCounts, WithheldBatchKeepsTheCountsOfTheLastAcceptedOne) {
		auto s = Scene {};
		const auto id = s.dynamic(s.cube);
		std::ignore = s.draw();

		s.put(id, {}, s.parts);
		auto inputs = takeSceneTables(s.tables, s.geometry);
		s.tables.withhold(inputs.scene);
		EXPECT_EQ(inputs.scene.nodes.unboundedDraws, cubeDraws);
		requeueSceneTables(s.tables, s.geometry, std::move(inputs));
		EXPECT_EQ(s.draw().unboundedDraws, partsDraws);
	}

	TEST(SceneDrawCounts, RunningTotalEqualsARecountAfterRandomChanges) {
		auto random = std::mt19937 { 11u };
		auto s = Scene {};
		auto live = Vector<std::pair<InstanceId, DrawCounts>> {};
		for (auto step = 0; step < 2000; ++step) {
			const auto large = random() % 2u == 0u;
			const auto geometry = large ? s.parts : s.cube;
			const auto draws = large ? partsDraws : cubeDraws;
			const auto at = live.empty() ? 0uz : random() % live.size();
			switch (random() % 6u) {
				case 0u:
				case 1u: {
					live.emplace_back(s.dynamic(geometry), draws);
					break;
				}
				case 2u: {
					if (not live.empty()) {
						s.tables.free(live[at].first);
						live.erase(live.begin() + static_cast<std::ptrdiff_t>(at));
						s.queue->drain();
					}
					break;
				}
				case 3u: {
					if (not live.empty()) {
						s.put(live[at].first, {}, geometry);
						live[at].second = draws;
					}
					break;
				}
				case 4u: {
					s.drawWithoutGeometry();
					break;
				}
				default: {
					auto expected = DrawCounts {};
					for (const auto& [id, counted] : live) {
						expected += counted;
					}
					ASSERT_EQ(s.draw().unboundedDraws, expected) << step;
				}
			}
		}
		EXPECT_GT(live.size(), 100uz);
	}
}

/**/

namespace {
	Scene::Scene() {
		const auto sections = std::array {
			IndexRange { .firstIndex = 0u, .indexCount = 36u },
			IndexRange { .firstIndex = 36u, .indexCount = 384u },
			IndexRange { .firstIndex = 420u, .indexCount = 387u }
		};
		const auto id = geometry.add(
			GeometryDesc {
				.localSphere = { 0.F, 0.F, 0.F, std::sqrt(3.F) },
				.localMin = math::fvec3 { -1.F },
				.localMax = math::fvec3 { 1.F },
				.vertexOffset = 0u,
				.sections = sections
			},
			PoolLimits { .vertexCount = 1000uLL, .indexCount = 1000uLL }
		);
		EXPECT_TRUE(id.has_value());
		parts = id.value_or(GeometryId {});
	}

	NodeList Scene::draw() {
		auto inputs = takeSceneTables(tables, geometry);
		auto nodes = inputs.scene.nodes;
		inputs.scattered = true;
		inputs.bounded = true;
		EXPECT_TRUE(acceptSceneTables(tables, geometry, std::move(inputs)));
		return nodes;
	}

	void Scene::drawWithoutGeometry() {
		tables.accept(tables.takeUploads());
	}

	InstanceId Scene::dynamic(const GeometryId geometry_) {
		const auto id = tables.allocateDynamic();
		EXPECT_TRUE(id.has_value());
		put(*id, {}, geometry_);
		return *id;
	}
}
