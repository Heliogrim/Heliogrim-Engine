#pragma once

#include <gtest/gtest.h>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Scene.Gpu;
import std;
#endif

namespace hg::test {
	/** Scene and geometry tables without a device, with one geometry to place. */
	struct TestScene {
	public:
		explicit TestScene(ref<const engine::graphics::scene::GpuSceneBudget> budget_ = {}) :
			queue(make_smr<engine::graphics::RetireQueue>()),
			tables(queue, {}, budget_),
			geometry(queue) {
			const auto section = engine::graphics::IndexRange { .firstIndex = 0u, .indexCount = 36u };
			const auto id = geometry.add(
				engine::graphics::GeometryDesc {
					.localSphere = { 0.F, 0.F, 0.F, std::sqrt(3.F) },
					.localMin = math::fvec3 { -1.F },
					.localMax = math::fvec3 { 1.F },
					.vertexOffset = 0u,
					.sections = { &section, 1uz }
				},
				engine::graphics::PoolLimits { .vertexCount = 100uLL, .indexCount = 100uLL }
			);
			EXPECT_TRUE(id.has_value());
			cube = id.value_or(engine::graphics::GeometryId {});
		}

	public:
		Arc<engine::graphics::RetireQueue> queue;
		engine::graphics::scene::GpuSceneTables tables;
		engine::graphics::GeometryTables geometry;
		// Local box from -1 to 1.
		engine::graphics::GeometryId cube;
		Opt<engine::graphics::scene::GroupId> lastGroup;

	public:
		/** Allocates one static group, its id is `lastGroup`. */
		[[nodiscard]] Vector<engine::graphics::scene::InstanceId> group(const u32 count_) {
			auto ids = Vector<engine::graphics::scene::InstanceId>(count_);
			const auto centres = Vector<math::fvec3>(count_);
			lastGroup = tables.allocateGroup({}, true, centres, ids);
			EXPECT_TRUE(lastGroup.has_value());
			return ids;
		}

		void put(const engine::graphics::scene::InstanceId id_, ref<const math::fvec3> position_) {
			put(id_, position_, cube);
		}

		void put(
			const engine::graphics::scene::InstanceId id_,
			ref<const math::fvec3> position_,
			const engine::graphics::GeometryId geometry_
		) {
			tables.write(
				id_,
				engine::graphics::scene::InstanceTransform {
					.row0 = { 1.F, 0.F, 0.F, position_.x },
					.row1 = { 0.F, 1.F, 0.F, position_.y },
					.row2 = { 0.F, 0.F, 1.F, position_.z }
				},
				engine::graphics::scene::InstanceRefs { .geometry = geometry_ }
			);
		}
	};
}
