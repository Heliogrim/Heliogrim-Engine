#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/ExecutorGpu.hpp"
#include "../Harness/SceneTablesUpload.hpp"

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
using namespace hg::test::gpu;

namespace {
	constexpr auto budget = GpuSceneBudget { .initialInstances = 1024u, .maximumInstances = 4096u, .growthFactor = 1.5F };
	constexpr auto infinity = std::numeric_limits<f32>::infinity();

	struct Distances {
		f32 reach;
		f32 shadow;
	};

	[[nodiscard]] Distances distancesOf(ref<const InstanceBlock> block_);

	/** A rotated, scaled and shifted affine that differs per seed. */
	[[nodiscard]] InstanceTransform affineOf(const u32 seed_);
}

namespace hg::test {
	class SceneBlockBounds :
		public TableReadback<ExecutorGpu> {
	protected:
		Arc<RetireQueue> queue = make_smr<RetireQueue>();

	protected:
		void TearDown() override {
			queue->drain();
			ExecutorGpu::TearDown();
		}

		/** A flat box, so an axis mix-up in the shader shows. */
		[[nodiscard]] GeometryId addBox(ref<GeometryTables> geometry_) {
			const auto section = IndexRange { .firstIndex = 0u, .indexCount = 36u };
			const auto id = geometry_.add(
				GeometryDesc {
					.localSphere = { 0.F, 0.F, 0.F, 4.F },
					.localMin = { -1.F, -2.F, -.25F },
					.localMax = { 3.F, .5F, .125F },
					.vertexOffset = 0u,
					.sections = { &section, 1uz }
				},
				PoolLimits { .vertexCount = 100uLL, .indexCount = 100uLL }
			);
			EXPECT_TRUE(id.has_value());
			return id.value_or(GeometryId {});
		}

		[[nodiscard]] Vector<InstanceId> addGroup(ref<GpuSceneTables> tables_, const u32 count_) {
			auto ids = Vector<InstanceId>(count_);
			const auto centres = Vector<math::fvec3>(count_);
			EXPECT_TRUE(tables_.allocateGroup({}, true, centres, ids).has_value());
			return ids;
		}

		/** Draws one frame and returns the block records the GPU holds after it. */
		[[nodiscard]] Vector<InstanceBlock> draw(ref<GpuSceneTables> tables_, ref<GeometryTables> geometry_) {
			auto inputs = takeSceneTables(tables_, geometry_);
			const auto words = run(inputs);
			inputs.scattered = true;
			inputs.bounded = true;
			EXPECT_TRUE(acceptSceneTables(tables_, geometry_, std::move(inputs)));

			const auto& bytes = words[static_cast<u32>(SceneTable::eInstanceBlocks)];
			auto blocks = Vector<InstanceBlock>(bytes.size() * sizeof(u32) / sizeof(InstanceBlock));
			for (auto i = 0uz; i < blocks.size(); ++i) {
				blocks[i] = recordAt<InstanceBlock>(bytes, i);
			}
			return blocks;
		}

		/** The host box holds the GPU box, and is no more than rounding larger. */
		static void expectInsideHostBox(ref<const GpuSceneTables> tables_, ref<const InstanceBlock> block_, const u32 index_) {
			constexpr auto slack = 1e-2F;
			const auto host = tables_.boundsOf(index_);
			ASSERT_TRUE(host.has_value());
			for (auto axis = 0; axis < 3; ++axis) {
				EXPECT_LE(host->min[axis], block_.min[axis]) << "block " << index_ << " axis " << axis;
				EXPECT_NEAR(host->min[axis], block_.min[axis], slack);
				EXPECT_GE(host->max[axis], block_.max[axis]) << "block " << index_ << " axis " << axis;
				EXPECT_NEAR(host->max[axis], block_.max[axis], slack);
			}
		}
	};

	TEST_F(SceneBlockBounds, GpuBoxesMatchTheHost) {
		auto tables = GpuSceneTables { queue, device(), budget };
		auto geometry = GeometryTables { queue, device() };
		const auto box = addBox(geometry);
		// three blocks, so one dispatch covers several
		const auto ids = addGroup(tables, 600u);
		for (const auto id : ids) {
			tables.write(id, affineOf(id.index), InstanceRefs { .geometry = box });
		}

		auto blocks = draw(tables, geometry);
		for (auto i = 0u; i < 3u; ++i) {
			expectInsideHostBox(tables, blocks[i], i);
			EXPECT_NE(blocks[i].count & 0xFFFFu, 0u);
			EXPECT_EQ(blocks[i].flags & 0xFFFFu, static_cast<u32>(BlockFlag::eStatic));
		}

		// an escaped and a freed instance leave the box
		auto far = affineOf(0u);
		far.row0.w = 5000.F;
		tables.write(ids[0], far, InstanceRefs { .geometry = box });
		tables.write(ids[1], far, InstanceRefs { .geometry = box });
		EXPECT_GT(draw(tables, geometry)[0].max.x, 4000.F);
		tables.markEscaped(ids[0]);
		tables.free(ids[1]);
		blocks = draw(tables, geometry);
		EXPECT_LT(blocks[0].max.x, 4000.F);
		expectInsideHostBox(tables, blocks[0], 0u);

		// blocks 0 and 2 are not neighbours, so they need two dispatches
		tables.write(ids[2], affineOf(7u), InstanceRefs { .geometry = box });
		tables.write(ids[599], far, InstanceRefs { .geometry = box });
		blocks = draw(tables, geometry);
		EXPECT_GT(blocks[2].max.x, 4000.F);
		for (auto i = 0u; i < 3u; ++i) {
			expectInsideHostBox(tables, blocks[i], i);
		}
	}

	TEST_F(SceneBlockBounds, NeverWrittenInstanceIsOutsideTheBox) {
		auto tables = GpuSceneTables { queue, device(), budget };
		auto geometry = GeometryTables { queue, device() };
		auto far = affineOf(0u);
		far.row0.w = 5000.F;
		tables.write(addGroup(tables, 3u)[0], far, InstanceRefs { .geometry = addBox(geometry) });

		const auto block = draw(tables, geometry)[0];
		EXPECT_GT(block.min.x, 4000.F);
		expectInsideHostBox(tables, block, 0u);
	}

	TEST_F(SceneBlockBounds, OnlyAShrunkHostBoxIsAViolation) {
		auto tables = GpuSceneTables { queue, device(), budget };
		auto geometry = GeometryTables { queue, device() };
		const auto box = addBox(geometry);
		for (const auto id : addGroup(tables, 600u)) {
			tables.write(id, affineOf(id.index), InstanceRefs { .geometry = box });
		}

		const auto blocks = draw(tables, geometry);
		auto nodes = NodeList {};
		for (auto i = 0u; i < 3u; ++i) {
			nodes.blocks.push_back(i);
			nodes.statics.push_back(StaticNode { .bounds = tables.boundsOf(i).value(), .count = 200u });
		}
		EXPECT_EQ(boundViolations(nodes, blocks), 0u);

		nodes.statics[1].bounds.min.x += 1.F;
		EXPECT_EQ(boundViolations(nodes, blocks), 1u);
	}

	TEST_F(SceneBlockBounds, DistancesFollowTheClassesAndRoundUp) {
		auto tables = GpuSceneTables { queue, device(), budget };
		auto geometry = GeometryTables { queue, device() };
		const auto box = addBox(geometry);
		const auto id = addGroup(tables, 1u)[0];
		const auto caster = InstanceRefs { .geometry = box, .flags = static_cast<u32>(InstanceFlag::eCastShadow) };
		tables.write(id, affineOf(1u), caster);

		auto got = distancesOf(draw(tables, geometry)[0]);
		EXPECT_EQ(got.reach, infinity);
		EXPECT_EQ(got.shadow, infinity);

		ASSERT_TRUE(geometry.setCullClass(box, 7u));
		// exact halves, a value between two halves, a subnormal half, the largest half and one above it
		for (const auto distance : std::array { 1.F, 150.F, 1000.3F, 1e-6F, 65504.F, 65505.F }) {
			ASSERT_TRUE(tables.setCullClass(7u, CullClass { .maxDistance = distance, .shadowMaxDistance = distance * .5F }));
			got = distancesOf(draw(tables, geometry)[0]);
			EXPECT_EQ(got.reach, distancesOf(InstanceBlock { .count = packCount(0u, distance) }).reach) << distance;
			EXPECT_EQ(got.shadow, distancesOf(InstanceBlock { .count = packCount(0u, distance * .5F) }).reach) << distance;
			EXPECT_GE(got.reach, distance);
		}

		tables.write(id, affineOf(1u), InstanceRefs { .geometry = box });
		EXPECT_EQ(distancesOf(draw(tables, geometry)[0]).shadow, -1.F);
	}

	TEST_F(SceneBlockBounds, BlockWithoutGeometryIsEmpty) {
		auto tables = GpuSceneTables { queue, device(), budget };
		auto geometry = GeometryTables { queue, device() };
		std::ignore = addBox(geometry);
		tables.write(addGroup(tables, 1u)[0], affineOf(1u), InstanceRefs {});

		const auto block = draw(tables, geometry)[0];
		EXPECT_EQ(block.min.x, infinity);
		EXPECT_EQ(block.max.x, -infinity);
	}
}

/**/

namespace {
	Distances distancesOf(ref<const InstanceBlock> block_) {
		return Distances { glm::unpackHalf2x16(block_.count >> 16u).x, glm::unpackHalf2x16(block_.flags >> 16u).x };
	}

	InstanceTransform affineOf(const u32 seed_) {
		const auto angle = static_cast<f32>(seed_) * .37F;
		const auto scale = 1.F + static_cast<f32>(seed_ % 5u) * .5F;
		const auto c = std::cos(angle) * scale;
		const auto s = std::sin(angle) * scale;
		const auto shift = static_cast<f32>(seed_ % 101u) * 1.7F;
		return InstanceTransform {
			.row0 = { c, 0.F, s, shift - 80.F },
			.row1 = { 0.F, -scale, 0.F, shift * .5F },
			.row2 = { -s, 0.F, c, 40.F - shift }
		};
	}
}
