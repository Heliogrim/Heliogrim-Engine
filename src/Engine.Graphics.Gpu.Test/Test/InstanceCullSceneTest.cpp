#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/CullGpu.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg::test::gpu;

namespace {
	constexpr auto blockSizes = std::array { 1u, 63u, 64u, 65u, 256u };
	constexpr auto slotCount = 449u;
	constexpr auto geometryCount = 4u;
	constexpr auto sceneViews = 40u;
	constexpr auto batchViews = 32u;
	constexpr auto bannedLayer = 0x10u;
	// spread over every block and the four loop steps of the last one
	constexpr auto escapedSlots = std::array { 30u, 100u, 150u, 200u, 300u, 390u, 420u, 440u, 448u };

	/** Why the reference drops an instance, in the order of the tests; eNone is visible. */
	enum class Reject : u8 {
		eHidden,
		eGeometry,
		eCaster,
		eExcluded,
		eLayers,
		eDistance,
		eSphere,
		ePlanes,
		eScreen,
		eNone
	};

	constexpr auto rejectCount = static_cast<std::size_t>(Reject::eNone) + 1uz;

	struct Verdict {
		Reject reason = Reject::eNone;
		/** A tested value is closer than 1 % to its border. */
		bool nearBorder = false;
	};

	struct Scene {
		CullScene tables {};
		Vector<InstanceBlock> blocks {};
		InstanceBlock escaped {};
	};

	[[nodiscard]] ViewRecord makeSceneView(const u32 index_);

	/** Double precision reference of one instance against one view. */
	[[nodiscard]] Verdict judge(ref<const CullScene> scene_, const u32 slot_, ref<const ViewRecord> view_);

	[[nodiscard]] Scene makeScene();

	/** Gives the static blocks of the scene real bounds and lets them be culled; returns their node list. */
	[[nodiscard]] NodeList boundStatics(ref<Scene> scene_);

	[[nodiscard]] CullInputs makeInputs(ref<const Scene> scene_, const std::span<const u32> views_);

	[[nodiscard]] Vector<u32> firstViews(const u32 count_);

	/** Sorted; fails the test on a case near a border. */
	[[nodiscard]] Vector<u32> expectedSlots(ref<const Scene> scene_, ref<const ViewRecord> view_);

	/** Sorted slots of the written entries of one view. */
	[[nodiscard]] Vector<u32> listedSlots(ref<const BatchResult> result_, ref<const CullViewRange> range_, const u32 count_);

	void expectEveryReason(ref<const Scene> scene_, const u32 viewCount_);

	/** Every view of every batch lists what the reference lists and drops nothing. */
	void expectLists(ref<const Scene> scene_, ref<const CullInputs> inputs_, const std::span<const BatchResult> results_);

	/** What the counting shader adds up for one view. */
	[[nodiscard]] CullCounters expectedCounters(ref<const Scene> scene_, ref<const ViewRecord> view_);
}

namespace hg::test::gpu {
	class InstanceCullInstances :
		public CullGpu {
	protected:
		void expectViews(const u32 viewCount_);
	};

	TEST(InstanceCullReference, SceneKeepsClearOfTheBorders) {
		const auto scene = makeScene();
		const auto inputs = makeInputs(scene, firstViews(sceneViews));
		expectFitsTables(inputs, scene.blocks, &scene.tables);
		EXPECT_EQ(scene.blocks.size(), blockSizes.size());
		EXPECT_EQ(inputs.instanceCount, slotCount);

		auto bounded = scene;
		const auto limits = instanceLimits(inputs.views, boundStatics(bounded));
		ASSERT_EQ(limits.size(), inputs.views.size());
		for (auto v = 0uz; v < limits.size(); ++v) {
			EXPECT_LE(expectedSlots(scene, inputs.views[v]).size(), limits[v]) << "view " << v;
		}

		EXPECT_TRUE(std::ranges::any_of(limits, [](const u32 limit_) { return limit_ < slotCount; }));
		for (const auto count : { 5u, 21u, sceneViews }) {
			expectEveryReason(scene, count);
		}

		const auto main = expectedSlots(scene, inputs.views[0]);
		auto first = 0u;
		for (const auto size : blockSizes) {
			const auto found = std::ranges::lower_bound(main, first);
			ASSERT_NE(found, main.end()) << "instance blocks, block at " << first;
			EXPECT_LT(*found, first + size) << "instance blocks, block at " << first;
			first += size;
		}

		EXPECT_TRUE(std::ranges::any_of(
			escapedSlots,
			[&](const u32 slot_) { return std::ranges::binary_search(main, slot_); }
		));
		EXPECT_GT(expectedSlots(scene, makeSceneView(5u)).size(), 4uz);
	}

	TEST_F(InstanceCullInstances, OneView) {
		expectViews(1u);
	}

	TEST_F(InstanceCullInstances, MainViewAndFourCascades) {
		expectViews(5u);
	}

	TEST_F(InstanceCullInstances, TwentyOneViews) {
		expectViews(21u);
	}

	TEST_F(InstanceCullInstances, FortyViewsInTwoBatches) {
		expectViews(sceneViews);
	}

	TEST_F(InstanceCullInstances, DropsTheEntriesBeyondTheRange) {
		constexpr auto capacity = 4u;
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, std::array { 0u, 5u, 6u });
		inputs.ranges[1].capacity = capacity;
		inputs.ranges[2].first = inputs.ranges[1].first + capacity;

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].counts.size(), 3uz);

		for (auto v = 0uz; v < 3uz; ++v) {
			const auto expected = expectedSlots(scene, inputs.views[v]);
			const auto [count, dropped] = results[0].counts[v];
			const auto listed = listedSlots(results[0], inputs.ranges[v], count);
			EXPECT_EQ(count, expected.size()) << "view " << v;

			if (v != 1uz) {
				EXPECT_EQ(dropped, 0u) << "view " << v;
				EXPECT_EQ(listed, expected) << "view " << v;
				continue;
			}

			ASSERT_GT(expected.size(), capacity);
			EXPECT_EQ(dropped, expected.size() - capacity);
			EXPECT_EQ(listed.size(), capacity);
			EXPECT_EQ(std::ranges::adjacent_find(listed), listed.end());
			EXPECT_TRUE(std::ranges::includes(expected, listed));
		}
	}

	void InstanceCullInstances::expectViews(const u32 viewCount_) {
		const auto scene = makeScene();
		const auto inputs = makeInputs(scene, firstViews(viewCount_));
		if (viewCount_ >= 5u) {
			expectEveryReason(scene, viewCount_);
		}

		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);
	}

	TEST_F(InstanceCullInstances, CountsWhyInstancesAreRejected) {
		auto scene = makeScene();
		// only the flag check of the direct path keeps an escaped slot, also in its block, from being counted twice
		scene.tables.refs[scene.tables.escapedSlots[0]].flags &= ~static_cast<u32>(InstanceFlag::eVisible);
		const auto inputs = makeInputs(scene, firstViews(5u));
		expectEveryReason(scene, 5u);

		const auto results = cull(
			inputs,
			scene.blocks,
			static_cast<u32>(scene.blocks.size()),
			&scene.tables,
			engine::render::graph::CullChecks::eCount
		);
		expectLists(scene, inputs, results);

		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].counters.size(), 5uz);
		for (auto v = 0u; v < 5u; ++v) {
			const auto expected = expectedCounters(scene, inputs.views[v]);
			const auto& counted = results[0].counters[v];
			EXPECT_EQ(counted.flags, expected.flags) << "view " << v;
			EXPECT_EQ(counted.layers, expected.layers) << "view " << v;
			EXPECT_EQ(counted.distance, expected.distance) << "view " << v;
			EXPECT_EQ(counted.volume, expected.volume) << "view " << v;
			EXPECT_EQ(counted.size, expected.size) << "view " << v;
			EXPECT_EQ(counted.duplicates, 0u) << "view " << v;
		}
	}

	TEST_F(InstanceCullInstances, FindsADuplicatedNode) {
		const auto scene = makeScene();
		auto inputs = makeInputs(scene, firstViews(1u));
		// block 0 holds one instance, which the camera sees
		inputs.roots.push_back(0u);
		const auto expected = expectedSlots(scene, inputs.views[0]);
		ASSERT_LT(expected.size(), inputs.ranges[0].capacity);

		const auto results = cull(
			inputs,
			scene.blocks,
			static_cast<u32>(scene.blocks.size()),
			&scene.tables,
			engine::render::graph::CullChecks::eCount
		);
		ASSERT_EQ(results.size(), 1uz);
		ASSERT_EQ(results[0].counts.size(), 1uz);
		ASSERT_EQ(results[0].counters.size(), 1uz);
		EXPECT_EQ(results[0].counts[0].count, expected.size() + 1uz);
		EXPECT_EQ(results[0].counts[0].dropped, 0u);
		EXPECT_EQ(results[0].counters[0].duplicates, 1u);
	}

	TEST_F(InstanceCullInstances, StaysWithinTheInstanceLimits) {
		auto scene = makeScene();
		const auto nodes = boundStatics(scene);

		auto views = Vector<ViewRecord> {};
		auto units = Vector<BatchUnit> {};
		for (auto v = 0u; v < 21u; ++v) {
			views.push_back(makeSceneView(v));
			units.emplace_back(0u, v, 1u);
		}

		auto inputs = makeCullInputs(views, units, nodes);
		inputs.geometryCount = geometryCount;
		inputs.instanceCount = slotCount;

		const auto limits = instanceLimits(views, nodes);
		const auto results = cull(inputs, scene.blocks, static_cast<u32>(scene.blocks.size()), &scene.tables);
		expectLists(scene, inputs, results);

		for (auto b = 0uz; b < results.size(); ++b) {
			for (auto v = 0uz; v < results[b].counts.size(); ++v) {
				const auto view = inputs.batches[b].firstView + v;
				EXPECT_LE(results[b].counts[v].count, limits[inputs.viewOf[view]]) << "view " << inputs.viewOf[view];
			}
		}
	}
}

/**/

namespace {
	ViewRecord makeSceneView(const u32 index_) {
		auto view = makeView(index_ % templateViews);
		const auto shadow = (view.flags & 15u) == static_cast<u32>(ViewKind::eShadow);
		view.projScale = shadow ? 3.F : 100.F;
		if (shadow) {
			view.flags |= static_cast<u32>(ViewFlag::eOrthographic);
		}

		view.excludeMask = bannedLayer;
		if (index_ % 5u == 2u) {
			view.includeMask = 0x3u;
			view.excludeMask = bannedLayer | 0x4u;
		}

		view.minScreenSizeScale = 1.F + 0.5F * static_cast<f32>(index_ % 3u);
		if (index_ % 4u == 3u) {
			view.distanceOrigin = math::fvec3 { 4.F, -2.F, -6.F };
		}

		if (index_ % templateViews == 4u) {
			view.sphere = math::fvec4 { 0.F, 0.F, -50.F, 120.F };
		}

		return view;
	}

	Verdict judge(ref<const CullScene> scene_, const u32 slot_, ref<const ViewRecord> view_) {
		const auto& refs = scene_.refs[slot_];
		const auto& transform = scene_.transforms[slot_];
		const auto shadow = (view_.flags & 15u) == static_cast<u32>(ViewKind::eShadow);

		if ((refs.flags & static_cast<u32>(InstanceFlag::eVisible)) == 0u) {
			return Verdict { .reason = Reject::eHidden, .nearBorder = false };
		}

		if (refs.geometry.index >= geometryCount) {
			return Verdict { .reason = Reject::eGeometry, .nearBorder = false };
		}

		if (shadow && (refs.flags & static_cast<u32>(InstanceFlag::eCastShadow)) == 0u) {
			return Verdict { .reason = Reject::eCaster, .nearBorder = false };
		}

		if ((refs.layerMask & view_.excludeMask) != 0u) {
			return Verdict { .reason = Reject::eExcluded, .nearBorder = false };
		}

		if ((refs.layerMask & view_.includeMask) == 0u) {
			return Verdict { .reason = Reject::eLayers, .nearBorder = false };
		}

		// world box of the 8 transformed corners, relative to the camera
		const auto& geometry = scene_.geometries[refs.geometry.index];
		const auto rows = std::array { transform.row0, transform.row1, transform.row2 };
		const auto cells = std::array { transform.cell.x, transform.cell.y, transform.cell.z };
		auto low = std::array<f64, 3> {};
		auto high = std::array<f64, 3> {};
		low.fill(std::numeric_limits<f64>::infinity());
		high.fill(-std::numeric_limits<f64>::infinity());

		for (auto corner = 0u; corner < 8u; ++corner) {
			const auto x = f64 { (corner & 1u) != 0u ? geometry.localMax.x : geometry.localMin.x };
			const auto y = f64 { (corner & 2u) != 0u ? geometry.localMax.y : geometry.localMin.y };
			const auto z = f64 { (corner & 4u) != 0u ? geometry.localMax.z : geometry.localMin.z };
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				const auto& row = rows[axis];
				const auto at = cells[axis] * cellSize - eye[axis] + f64 { row.w } +
					f64 { row.x } * x + f64 { row.y } * y + f64 { row.z } * z;
				low[axis] = std::min(low[axis], at);
				high[axis] = std::max(high[axis], at);
			}
		}

		const auto centre = std::array {
			(low[0] + high[0]) * 0.5, (low[1] + high[1]) * 0.5, (low[2] + high[2]) * 0.5
		};

		const auto radius = 0.5 * std::hypot(high[0] - low[0], high[1] - low[1], high[2] - low[2]);
		const auto range = std::hypot(centre[0], centre[1], centre[2]);

		auto near = false;
		const auto within = [&](const f64 slack_, const f64 scale_) {
			near = near || std::abs(slack_) < 0.01 * scale_;
			return slack_ >= 0.;
		};

		const auto distanceTo = [&](const f64 x_, const f64 y_, const f64 z_) {
			const auto point = std::array { x_, y_, z_ };
			auto gaps = std::array<f64, 3> {};
			for (auto axis = 0uz; axis < 3uz; ++axis) {
				gaps[axis] = std::max({ low[axis] - point[axis], point[axis] - high[axis], 0. });
			}

			return std::hypot(gaps[0], gaps[1], gaps[2]);
		};

		const auto word = scene_.geometryClasses[refs.geometry.index / 4u];
		const auto& limits = scene_.classes[(word >> ((refs.geometry.index % 4u) * 8u)) & 255u];

		const auto maxDistance = f64 { shadow ? limits.shadowMaxDistance : limits.maxDistance };
		if (maxDistance > 0.) {
			const auto limit = maxDistance * f64 { view_.cullDistanceScale };
			const auto& origin = view_.distanceOrigin;
			if (not within(limit - distanceTo(f64 { origin.x }, f64 { origin.y }, f64 { origin.z }), limit)) {
				return Verdict { .reason = Reject::eDistance, .nearBorder = near };
			}
		}

		const auto& sphere = view_.sphere;
		const auto reach = f64 { sphere.w };
		const auto away = distanceTo(f64 { sphere.x }, f64 { sphere.y }, f64 { sphere.z });
		if (std::isfinite(reach) && not within(reach - away, reach)) {
			return Verdict { .reason = Reject::eSphere, .nearBorder = near };
		}

		for (const auto& plane : view_.frustum) {
			const auto slack = f64 { plane.w } +
				std::max(f64 { plane.x } * low[0], f64 { plane.x } * high[0]) +
				std::max(f64 { plane.y } * low[1], f64 { plane.y } * high[1]) +
				std::max(f64 { plane.z } * low[2], f64 { plane.z } * high[2]);
			if (not within(slack, std::max(range, 1.))) {
				return Verdict { .reason = Reject::ePlanes, .nearBorder = near };
			}
		}

		const auto orthographic = (view_.flags & static_cast<u32>(ViewFlag::eOrthographic)) != 0u;
		const auto smallest = f64 { limits.minScreenSize } * f64 { view_.minScreenSizeScale };
		if (smallest > 0. && (orthographic || not within(radius - range, radius))) {
			const auto size = radius * f64 { view_.projScale } / (orthographic ? 1. : range);
			if (not within(size - smallest, smallest)) {
				return Verdict { .reason = Reject::eScreen, .nearBorder = near };
			}
		}

		return Verdict { .reason = Reject::eNone, .nearBorder = near };
	}

	Scene makeScene() {
		constexpr auto layers = std::array { 1u, 2u, 5u, 8u, bannedLayer | 1u, 1u };
		constexpr auto boxes = std::array {
			std::pair { std::array { 0.F, 0.F, 0.F }, std::array { 2.F, 1.F, 1.F } },
			std::pair { std::array { -0.5F, 1.F, -1.F }, std::array { 1.5F, 2.F, 0.5F } },
			std::pair { std::array { 1.F, -2.F, 0.F }, std::array { 3.F, 0.F, 4.F } },
			std::pair { std::array { -2.F, -0.5F, 0.5F }, std::array { -1.F, 0.5F, 1.5F } }
		};

		auto scene = Scene {};
		auto& tables = scene.tables;
		for (const auto& [low, high] : boxes) {
			auto entry = GeometryEntry {};
			entry.localMin = math::fvec3 { low[0], low[1], low[2] };
			entry.localMax = math::fvec3 { high[0], high[1], high[2] };
			tables.geometries.push_back(entry);
		}

		// geometry n has class n
		tables.geometryClasses.push_back(0x03020100u);
		tables.classes = {
			CullClass { .maxDistance = 0.F, .minScreenSize = 0.F, .shadowMaxDistance = 0.F, .lodBias = 0.F },
			CullClass { .maxDistance = 60.F, .minScreenSize = 0.F, .shadowMaxDistance = 0.F, .lodBias = 0.F },
			CullClass { .maxDistance = 120.F, .minScreenSize = 0.F, .shadowMaxDistance = 30.F, .lodBias = 0.F },
			CullClass { .maxDistance = 0.F, .minScreenSize = 4.F, .shadowMaxDistance = 0.F, .lodBias = 0.F }
		};

		tables.escapedSlots.assign(escapedSlots.begin(), escapedSlots.end());

		auto views = Vector<ViewRecord> {};
		for (auto v = 0u; v < sceneViews; ++v) {
			views.push_back(makeSceneView(v));
		}

		auto generator = std::mt19937 { 20261230u };
		const auto unit = [&] { return static_cast<f64>(generator()) / 4294967296.; };

		tables.transforms.resize(slotCount);
		tables.refs.resize(slotCount);
		for (auto slot = 0u; slot < slotCount; ++slot) {
			const auto escaped = std::ranges::contains(escapedSlots, slot);
			auto& refs = tables.refs[slot];
			refs.geometry.index = slot % geometryCount;
			refs.flags = static_cast<u32>(InstanceFlag::eVisible) | static_cast<u32>(InstanceFlag::eCastShadow);
			refs.layerMask = layers[(slot / geometryCount) % layers.size()];
			if (escaped) {
				refs.flags |= static_cast<u32>(InstanceFlag::eEscaped);
				refs.layerMask = 1u;

			} else {
				if (slot % 17u == 5u) {
					refs.flags &= ~static_cast<u32>(InstanceFlag::eVisible);
				}

				if (slot % 11u == 3u) {
					refs.flags &= ~static_cast<u32>(InstanceFlag::eCastShadow);
				}

				if (slot % 29u == 7u) {
					refs.geometry.index = geometryCount + 3u;
				}
			}

			// rotation about z and x, then a non-uniform scale
			const auto a = 0.7 * slot;
			const auto b = 0.37 * slot;
			const auto scale = std::array { 1. + 0.5 * (slot % 3u), 0.5 + 0.4 * (slot % 4u), 1. + (slot % 2u) };
			const auto rotation = std::array {
				std::array { std::cos(a), -std::sin(a) * std::cos(b), std::sin(a) * std::sin(b) },
				std::array { std::sin(a), std::cos(a) * std::cos(b), -std::cos(a) * std::sin(b) },
				std::array { 0., std::sin(b), std::cos(b) }
			};

			const auto row = [&](const std::size_t axis_, const f64 translation_) {
				return math::fvec4 {
					static_cast<f32>(rotation[axis_][0] * scale[0]),
					static_cast<f32>(rotation[axis_][1] * scale[1]),
					static_cast<f32>(rotation[axis_][2] * scale[2]),
					static_cast<f32>(translation_)
				};
			};

			auto& transform = tables.transforms[slot];
			const auto cellX = slot % 50u == 0u ? 1 : 0;
			transform.cell = math::ivec3 { cellX, 0, 0 };

			// draws positions until no view has this instance near a border
			auto clear = false;
			for (auto attempt = 0u; attempt < 1000u && not clear; ++attempt) {
				const auto x = unit() * 120. - 60.;
				const auto y = unit() * 120. - 60.;
				const auto z = 30. - unit() * 180.;
				transform.row0 = row(0uz, eye[0] + x - cellX * cellSize);
				transform.row1 = row(1uz, eye[1] + y);
				transform.row2 = row(2uz, eye[2] + z);

				clear = std::ranges::none_of(
					views,
					[&](ref<const ViewRecord> view_) { return judge(tables, slot, view_).nearBorder; }
				);
				// the block of one entry is one the camera sees
				clear = clear && (slot != 0u || judge(tables, slot, views[0]).reason == Reject::eNone);
			}

			EXPECT_TRUE(clear) << "no position for slot " << slot;
		}

		constexpr auto distanceInfinity = 0x7C00u << 16u;
		constexpr auto noCull = static_cast<u32>(BlockFlag::eNoBlockCull);
		auto block = InstanceBlock {};
		for (const auto size : blockSizes) {
			block.count = size | distanceInfinity;
			block.flags = noCull | static_cast<u32>(BlockFlag::eStatic) | distanceInfinity;
			scene.blocks.push_back(block);
			block.first += size;
		}

		scene.escaped.count = static_cast<u32>(escapedSlots.size()) | distanceInfinity;
		scene.escaped.flags = noCull | static_cast<u32>(BlockFlag::eIndirect) |
			static_cast<u32>(BlockFlag::eEscapedList) | distanceInfinity;
		return scene;
	}

	NodeList boundStatics(ref<Scene> scene_) {
		const auto& tables = scene_.tables;
		auto nodes = NodeList {};
		for (auto i = 0u; i < scene_.blocks.size(); ++i) {
			auto& block = scene_.blocks[i];
			auto node = StaticNode {};
			const auto size = block.count & 511u;
			for (auto slot = block.first; slot < block.first + size; ++slot) {
				const auto& refs = tables.refs[slot];
				if (std::ranges::contains(escapedSlots, slot)) {
					continue;
				}

				++node.count;
				if (refs.geometry.index >= geometryCount) {
					continue;
				}

				const auto& transform = tables.transforms[slot];
				const auto& geometry = tables.geometries[refs.geometry.index];
				const auto rows = std::array { transform.row0, transform.row1, transform.row2 };
				const auto cells = std::array { transform.cell.x, transform.cell.y, transform.cell.z };
				for (auto corner = 0u; corner < 8u; ++corner) {
					const auto x = (corner & 1u) != 0u ? geometry.localMax.x : geometry.localMin.x;
					const auto y = (corner & 2u) != 0u ? geometry.localMax.y : geometry.localMin.y;
					const auto z = (corner & 4u) != 0u ? geometry.localMax.z : geometry.localMin.z;
					for (auto axis = 0uz; axis < 3uz; ++axis) {
						const auto& row = rows[axis];
						const auto at = static_cast<f32>(cells[axis] * cellSize) + row.w + row.x * x + row.y * y + row.z * z;
						node.bounds.min[axis] = std::min(node.bounds.min[axis], at - 0.01F);
						node.bounds.max[axis] = std::max(node.bounds.max[axis], at + 0.01F);
					}
				}
			}

			block.min = node.bounds.min;
			block.max = node.bounds.max;
			block.flags &= ~static_cast<u32>(BlockFlag::eNoBlockCull);
			nodes.blocks.push_back(i);
			nodes.statics.push_back(node);
		}

		nodes.escaped.push_back(scene_.escaped);
		nodes.unbounded = static_cast<u32>(escapedSlots.size());
		return nodes;
	}

	CullInputs makeInputs(ref<const Scene> scene_, const std::span<const u32> views_) {
		const auto count = static_cast<u32>(views_.size());
		auto inputs = CullInputs {};
		for (auto v = 0u; v < count; ++v) {
			inputs.views.push_back(makeSceneView(views_[v]));
			inputs.ranges.emplace_back((v % batchViews) * slotCount, slotCount);
		}

		for (auto first = 0u; first < count; first += batchViews) {
			inputs.batches.emplace_back(first / batchViews, first, std::min(batchViews, count - first));
		}

		for (auto i = 0u; i < scene_.blocks.size(); ++i) {
			inputs.roots.push_back(i);
		}

		inputs.roots.push_back(escapedNodeBit | 0u);
		inputs.escaped.push_back(scene_.escaped);
		inputs.visibleCapacity = std::min(count, batchViews) * slotCount;
		inputs.geometryCount = geometryCount;
		inputs.instanceCount = slotCount;
		return inputs;
	}

	Vector<u32> firstViews(const u32 count_) {
		auto views = Vector<u32>(count_, 0u);
		std::iota(views.begin(), views.end(), 0u);
		return views;
	}

	Vector<u32> expectedSlots(ref<const Scene> scene_, ref<const ViewRecord> view_) {
		auto slots = Vector<u32> {};
		for (auto slot = 0u; slot < slotCount; ++slot) {
			const auto [reason, nearBorder] = judge(scene_.tables, slot, view_);
			EXPECT_FALSE(nearBorder) << "slot " << slot << " is too close to a border";
			if (reason == Reject::eNone) {
				slots.push_back(slot);
			}
		}

		return slots;
	}

	Vector<u32> listedSlots(ref<const BatchResult> result_, ref<const CullViewRange> range_, const u32 count_) {
		const auto listed = std::min(count_, range_.capacity);
		auto slots = Vector<u32> {};
		if (u64 { range_.first } + listed > result_.visible.size()) {
			ADD_FAILURE() << "the range ends behind the visible buffer";
			return slots;
		}

		for (auto i = 0u; i < listed; ++i) {
			const auto [instance, lod] = result_.visible[range_.first + i];
			EXPECT_EQ(lod, 0u);
			slots.push_back(instance);
		}

		std::ranges::sort(slots);
		return slots;
	}

	void expectLists(ref<const Scene> scene_, ref<const CullInputs> inputs_, const std::span<const BatchResult> results_) {
		ASSERT_EQ(results_.size(), inputs_.batches.size());

		for (auto b = 0uz; b < results_.size(); ++b) {
			const auto& batch = inputs_.batches[b];
			ASSERT_EQ(results_[b].counts.size(), batch.viewCount);

			for (auto v = 0u; v < batch.viewCount; ++v) {
				const auto view = batch.firstView + v;
				const auto expected = expectedSlots(scene_, inputs_.views[view]);
				const auto [count, dropped] = results_[b].counts[v];
				const auto listed = listedSlots(results_[b], inputs_.ranges[view], count);
				EXPECT_EQ(count, expected.size()) << "view " << view;
				EXPECT_LE(count, inputs_.ranges[view].capacity) << "view " << view;
				EXPECT_EQ(dropped, 0u) << "view " << view;
				// equality also means: escaped instances once, no slot of an excluded layer
				EXPECT_EQ(listed, expected) << "view " << view;
			}
		}
	}

	CullCounters expectedCounters(ref<const Scene> scene_, ref<const ViewRecord> view_) {
		// by `Reject`, up to eNone
		constexpr auto fields = std::array {
			&CullCounters::flags, &CullCounters::flags, &CullCounters::flags,
			&CullCounters::layers, &CullCounters::layers, &CullCounters::distance,
			&CullCounters::volume, &CullCounters::volume, &CullCounters::size
		};

		static_assert(fields.size() == static_cast<std::size_t>(Reject::eNone));

		auto counters = CullCounters {};
		for (auto slot = 0u; slot < slotCount; ++slot) {
			const auto reason = static_cast<std::size_t>(judge(scene_.tables, slot, view_).reason);
			if (reason < fields.size()) {
				++(counters.*fields[reason]);
			}
		}

		return counters;
	}

	void expectEveryReason(ref<const Scene> scene_, const u32 viewCount_) {
		auto reasons = std::array<u32, rejectCount> {};
		for (auto v = 0u; v < viewCount_; ++v) {
			const auto view = makeSceneView(v);
			for (auto slot = 0u; slot < slotCount; ++slot) {
				++reasons[static_cast<std::size_t>(judge(scene_.tables, slot, view).reason)];
			}
		}

		for (auto i = 0uz; i < rejectCount; ++i) {
			EXPECT_GT(reasons[i], 0u) << "reason " << i << " with " << viewCount_ << " views";
		}
	}
}
