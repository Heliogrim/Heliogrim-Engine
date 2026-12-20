#pragma once

/* Jolt stays textual and has to precede every import in a TU (`import std;` forbids std headers after it). */
#include <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/Shape/Shape.h>

/**/

#include "ShapeFactory.hpp"

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
#endif

namespace hg::engine::physics {
	struct ShapeFactory::State {
		struct Slot {
			ShapeDesc desc = ShapeDesc {};
			JPH::ShapeRefC shape = nullptr;
			u32 refs = 0u;
			u32 generation = 0u;
		};

	public:
		Vector<Slot> slots = Vector<Slot> {};
		Vector<u32> freeSlots = Vector<u32> {};
		DenseMap<u64, Vector<u32>> byHash = DenseMap<u64, Vector<u32>> {};
		u32 live = 0u;

	public:
		/** Null for a stale or invalid handle. */
		[[nodiscard]] JPH::ShapeRefC shapeOf(const ShapeHandle handle_) const {

			if (handle_.index >= slots.size()) {
				return nullptr;
			}

			const auto& slot = slots[handle_.index];
			return slot.refs > 0u && slot.generation == handle_.generation ? slot.shape : nullptr;
		}
	};
}
