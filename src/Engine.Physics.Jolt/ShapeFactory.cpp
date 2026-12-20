#include <Jolt/Jolt.h>

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

/**/

#include "ShapeFactoryState.hpp"

/**/

#include "ShapeFactory.hpp"

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Physics;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace {
	[[nodiscard]] JPH::ShapeRefC createShape(ref<const ShapeDesc> desc_);
}

ShapeFactory::ShapeFactory() :
	_state(make_uptr<State>()) {}

ShapeFactory::~ShapeFactory() = default;

ShapeHandle ShapeFactory::acquire(ref<const ShapeDesc> desc_) {

	auto& bucket = _state->byHash[desc_.contentHash()];
	for (const auto index : bucket) {
		auto& slot = _state->slots[index];
		if (slot.desc == desc_) {
			++slot.refs;
			return ShapeHandle { index, slot.generation };
		}
	}

	auto index = u32 { 0u };
	if (not _state->freeSlots.empty()) {
		index = _state->freeSlots.back();
		_state->freeSlots.pop_back();
	} else {
		index = static_cast<u32>(_state->slots.size());
		_state->slots.emplace_back();
	}

	auto& slot = _state->slots[index];
	slot.desc = desc_;
	slot.shape = createShape(desc_);
	slot.refs = 1u;

	bucket.push_back(index);
	++_state->live;

	return ShapeHandle { index, slot.generation };
}

void ShapeFactory::release(const ShapeHandle handle_) {

	::hg::assertrt(handle_.index < _state->slots.size());

	auto& slot = _state->slots[handle_.index];
	::hg::assertrt(slot.refs > 0u && slot.generation == handle_.generation);

	if (--slot.refs > 0u) {
		return;
	}

	const auto hash = slot.desc.contentHash();
	auto& bucket = _state->byHash[hash];
	std::erase(bucket, handle_.index);
	if (bucket.empty()) {
		_state->byHash.erase(hash);
	}

	slot.shape = nullptr;
	++slot.generation;
	_state->freeSlots.push_back(handle_.index);
	--_state->live;
}

u32 ShapeFactory::liveShapes() const noexcept {
	return _state->live;
}

/**/

namespace {
	JPH::ShapeRefC createShape(ref<const ShapeDesc> desc_) {

		const auto smallest = desc_.kind == ShapeKind::eBox ?
			std::min({ desc_.halfExtent.x, desc_.halfExtent.y, desc_.halfExtent.z }) :
			desc_.radius;
		if (not(smallest >= minShapeSize)) {
			::hg::panic(std::format("ShapeFactory: shape size {} is below the minimum {}.", smallest, minShapeSize));
		}

		auto result = JPH::ShapeSettings::ShapeResult {};
		switch (desc_.kind) {
			case ShapeKind::eBox: {
				const auto settings = JPH::BoxShapeSettings {
					JPH::Vec3 { desc_.halfExtent.x, desc_.halfExtent.y, desc_.halfExtent.z }
				};
				result = settings.Create();
				break;
			}
			case ShapeKind::eSphere: {
				const auto settings = JPH::SphereShapeSettings { desc_.radius };
				result = settings.Create();
				break;
			}
			default: {
				::hg::panic("ShapeFactory: unknown ShapeKind.");
			}
		}

		if (result.HasError()) {
			::hg::panic(std::format("ShapeFactory: the backend rejected the shape description: {}.", result.GetError().c_str()));
		}

		return result.Get();
	}
}
