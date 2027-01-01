#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/CullGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::test::gpu;

namespace {
	struct Distance {
		f64 metres;
		u32 bits;
	};

	struct Node {
		std::array<f64, 3> centre {};
		std::array<f64, 3> extent { 2., 2., 2. };
		Distance camera { std::numeric_limits<f64>::infinity(), 0x7C00u };
		Distance shadow { std::numeric_limits<f64>::infinity(), 0x7C00u };
		u32 count = 1u;
		s32 cellX = 0;
		bool noCull = false;
		bool empty = false;
		bool escaped = false;
	};

	[[nodiscard]] Vector<Node> makeNodes();

	[[nodiscard]] InstanceBlock makeBlock(ref<const Node> node_);

	/** Double precision reference; fails the test if a box is closer than 1 % to a border. */
	[[nodiscard]] bool referenceSees(ref<const Node> node_, ref<const ViewRecord> view_);
}

namespace hg::test::gpu {
	class CullNodesGpu :
		public CullGpu {
	protected:
		void expectAllListed(const u32 rootCount_, const u32 leafLimit_);

		void expectMasks(const std::span<const CullBatch> batches_);
	};

	class InstanceCullArgs :
		public CullNodesGpu {};

	class InstanceCullNodes :
		public CullNodesGpu {};

	TEST_F(InstanceCullArgs, NoRoots) {
		expectAllListed(0u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, OneRoot) {
		expectAllListed(1u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, FullFirstRow) {
		expectAllListed(65535u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, SecondRow) {
		expectAllListed(65536u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, ManyRoots) {
		expectAllListed(70000u, std::numeric_limits<u32>::max());
	}

	TEST_F(InstanceCullArgs, DropsTheLeavesBeyondTheCapacity) {
		expectAllListed(70000u, 1000u);
	}

	TEST_F(InstanceCullNodes, MasksMatchTheReference) {
		const auto batches = std::array { CullBatch { .viewGroup = 0u, .firstView = 0u, .viewCount = templateViews } };
		expectMasks(batches);
	}

	TEST_F(InstanceCullNodes, MasksOfTwoBatchesMatchTheReference) {
		const auto batches = std::array {
			CullBatch { .viewGroup = 0u, .firstView = 0u, .viewCount = 32u },
			CullBatch { .viewGroup = 1u, .firstView = 32u, .viewCount = 8u }
		};

		expectMasks(batches);
	}

	void CullNodesGpu::expectAllListed(const u32 rootCount_, const u32 leafLimit_) {
		auto inputs = CullInputs {};
		inputs.views.push_back(makeView(0u));
		inputs.ranges.resize(1uz);
		inputs.batches.emplace_back(0u, 0u, 1u);
		inputs.pairCapacity = 1u;
		inputs.leafLimit = leafLimit_;

		auto blocks = Vector<InstanceBlock> {};
		for (auto i = 0u; i < rootCount_; ++i) {
			inputs.roots.push_back(i);
			blocks.push_back(makeBlock(Node { .noCull = true }));
		}

		const auto results = cull(inputs, blocks, rootCount_);
		ASSERT_EQ(results.size(), 1uz);
		const auto& args = results[0].args;
		const auto& leaves = results[0].leaves;
		const auto& marks = results[0].marks;

		const auto listed = std::min(rootCount_, leafLimit_);
		EXPECT_EQ(args.count, rootCount_);
		EXPECT_EQ(args.dropped, rootCount_ - listed);
		EXPECT_EQ(args.groups[0], std::min(listed, 65535u));
		EXPECT_EQ(args.groups[1], (listed + 65534u) / 65535u);
		EXPECT_EQ(args.groups[2], 1u);

		ASSERT_EQ(leaves.size(), listed);
		auto seen = Vector<u32>(rootCount_, 0u);
		for (const auto& leaf : leaves) {
			ASSERT_LT(leaf.node, rootCount_);
			EXPECT_EQ(leaf.mask, 1u);
			++seen[leaf.node];
		}

		for (auto i = 0u; i < rootCount_; ++i) {
			ASSERT_LE(seen[i], 1u) << i;
			ASSERT_EQ(marks[i], seen[i]) << i;
		}
	}

	void CullNodesGpu::expectMasks(const std::span<const CullBatch> batches_) {
		const auto nodes = makeNodes();
		auto inputs = CullInputs {};
		for (const auto& batch : batches_) {
			inputs.batches.push_back(batch);
			for (auto v = 0u; v < batch.viewCount; ++v) {
				inputs.views.push_back(makeView(static_cast<u32>(inputs.views.size()) % templateViews));
			}
		}

		inputs.ranges.resize(inputs.views.size());
		inputs.pairCapacity = 1u;

		auto blocks = Vector<InstanceBlock> {};
		for (const auto& node : nodes) {
			if (node.escaped) {
				inputs.roots.push_back(escapedNodeBit | static_cast<u32>(inputs.escaped.size()));
				inputs.escaped.push_back(makeBlock(node));

			} else {
				inputs.roots.push_back(static_cast<u32>(blocks.size()));
				blocks.push_back(makeBlock(node));
			}
		}

		const auto results = cull(inputs, blocks, static_cast<u32>(nodes.size()));
		ASSERT_EQ(results.size(), batches_.size());
		for (auto b = 0uz; b < batches_.size(); ++b) {
			auto expected = Vector<std::pair<u32, u32>> {};
			for (auto i = 0uz; i < nodes.size(); ++i) {
				auto mask = 0u;
				for (auto v = 0u; v < batches_[b].viewCount && nodes[i].count != 0u; ++v) {
					if (referenceSees(nodes[i], inputs.views[batches_[b].firstView + v])) {
						mask |= 1u << v;
					}
				}

				if (mask != 0u) {
					expected.emplace_back(inputs.roots[i], mask);
				}
			}

			auto actual = Vector<std::pair<u32, u32>> {};
			for (const auto& leaf : results[b].leaves) {
				actual.emplace_back(leaf.node, leaf.mask);
			}

			std::ranges::sort(expected);
			std::ranges::sort(actual);
			EXPECT_EQ(results[b].args.count, expected.size()) << "batch " << b;
			EXPECT_EQ(results[b].args.dropped, 0u) << "batch " << b;
			EXPECT_EQ(actual, expected) << "batch " << b;
		}
	}
}

/**/

namespace {
	Vector<Node> makeNodes() {
		constexpr auto inf = std::numeric_limits<f64>::infinity();
		constexpr auto at50 = Distance { 50., 0x5240u };
		constexpr auto at100 = Distance { 100., 0x5640u };
		constexpr auto at10 = Distance { 10., 0x4900u };
		constexpr auto noCasters = Distance { -1., 0xBC00u };
		// 2^-20, a subnormal half
		constexpr auto subnormal = Distance { 0.00000095367431640625, 16u };
		constexpr auto none = Distance { inf, 0x7C00u };

		return Vector<Node> {
			Node { .centre = { 0., 0., -20. } },
			Node { .centre = { 0., 0., 20. } },
			Node { .centre = { -60., 0., -20. } },
			Node { .centre = { 60., 0., -20. } },
			Node { .centre = { 0., 60., -20. } },
			Node { .centre = { 0., -60., -20. } },
			Node { .centre = { 0., 0., -1100. } },
			Node { .centre = { 0., 0., -0.2 }, .extent = { 0.1, 0.1, 0.1 } },
			Node { .centre = { 0., 0., -100. }, .camera = at50, .shadow = at50 },
			Node { .centre = { 0., 0., -100. }, .camera = at100, .shadow = at100 },
			Node { .centre = { 0., 0., -900. } },
			Node { .centre = { 0., 0., -20. }, .shadow = noCasters },
			Node { .empty = true },
			Node { .centre = { 0., 0., -20. }, .count = 0u },
			Node { .centre = { 0., 0., 500. }, .camera = at10, .noCull = true },
			Node { .centre = { 0., 0., -25. }, .escaped = true },
			// in the next cell, 3 m right of the eye
			Node { .centre = { 3., 0., -30. }, .cellX = 1 },
			Node { .centre = { 0., 0., -70. } },
			Node { .centre = { -25., 0., -20. }, .extent = { 8., 2., 2. } },
			Node { .centre = { 0., 0., -40. }, .camera = at10, .shadow = none },
			Node { .centre = { 0., 0., -40. }, .camera = none, .shadow = at10 },
			Node { .centre = { 0., 0., -20. }, .camera = subnormal }
		};
	}

	InstanceBlock makeBlock(ref<const Node> node_) {
		constexpr auto inf = std::numeric_limits<f32>::infinity();

		const auto corner = [&](const f64 sign_) {
			const auto axis = [&](const std::size_t at_) {
				const auto cell = at_ == 0uz ? node_.cellX * cellSize : 0.;
				return static_cast<f32>(eye[at_] + node_.centre[at_] + sign_ * node_.extent[at_] - cell);
			};

			return math::fvec3 { axis(0uz), axis(1uz), axis(2uz) };
		};

		auto block = InstanceBlock {};
		block.cell = math::ivec3 { node_.cellX, 0, 0 };
		block.min = node_.empty ? math::fvec3 { inf, inf, inf } : corner(-1.);
		block.max = node_.empty ? math::fvec3 { -inf, -inf, -inf } : corner(1.);
		block.count = node_.count | (node_.camera.bits << 16u);
		block.flags = (node_.noCull ? 1u : 0u) | (node_.shadow.bits << 16u);
		return block;
	}

	bool referenceSees(ref<const Node> node_, ref<const ViewRecord> view_) {
		if (node_.noCull) {
			return true;
		}

		if (node_.empty) {
			return false;
		}

		const auto shadow = (view_.flags & 15u) == static_cast<u32>(ViewKind::eShadow);
		const auto distance = shadow ? node_.shadow.metres : node_.camera.metres;
		if (shadow && distance < 0.) {
			return false;
		}

		auto seen = true;
		const auto check = [&](const f64 slack_, const f64 scale_) {
			EXPECT_GE(std::abs(slack_), 0.01 * scale_) << "a box is too close to a border";
			seen = seen && slack_ >= 0.;
		};

		auto squared = 0.;
		for (auto axis = 0uz; axis < 3uz; ++axis) {
			const auto gap = std::max(std::abs(node_.centre[axis]) - node_.extent[axis], 0.);
			squared += gap * gap;
		}

		for (const auto limit : { distance * static_cast<f64>(view_.cullDistanceScale), f64 { view_.sphere.w } }) {
			if (std::isfinite(limit)) {
				check(limit - std::sqrt(squared), limit);
			}
		}

		for (const auto& plane : view_.frustum) {
			const auto normal = std::array { f64 { plane.x }, f64 { plane.y }, f64 { plane.z } };
			auto reach = f64 { plane.w };
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				reach += normal[axis] * node_.centre[axis] + std::abs(normal[axis]) * node_.extent[axis];
			}

			const auto length = std::hypot(node_.centre[0], node_.centre[1], node_.centre[2]);
			check(reach, std::max(length, 1.) * 0.5);
		}

		return seen;
	}
}
