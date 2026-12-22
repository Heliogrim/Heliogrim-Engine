#include "BoxShapeCollisionModel.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.ACS;
import Engine.Asserts;
import Engine.Common;
import Engine.Logging;
import Engine.Physics.Components;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Reflect;

using namespace hg::engine::physics;
using namespace hg;

/**/

BoxShapeCollisionModel::BoxShapeCollisionModel(ref<SceneComponent> owner_) :
	InheritMeta(owner_) {}

BoxShapeCollisionModel::~BoxShapeCollisionModel() = default;

void BoxShapeCollisionModel::create(ref<PhysicsSceneSystem> system_) {

	auto world = system_.world();
	if (not world.has_value()) {
		return;
	}

	auto desc = ShapeDesc { .kind = ShapeKind::eBox, .halfExtent = math::fvec3 { 0.5F, 0.5F, 0.5F } };
	const auto origin = Cast<BoxShapeCollisionComponent>(owner());
	if (origin != nullptr) {
		const auto& extent = origin->extent;
		desc.halfExtent = math::fvec3 { extent.x / 2.F, extent.y / 2.F, extent.z / 2.F };

		const auto authored = std::min({ desc.halfExtent.x, desc.halfExtent.y, desc.halfExtent.z });
		if (not(authored >= minShapeSize)) {
			::hg::Logger::warn(
				"BoxShapeCollisionModel: authored half extent {} is below the minimum, using {}.",
				authored,
				minShapeSize
			);
			desc.halfExtent = math::fvec3 {
				std::max(desc.halfExtent.x, minShapeSize),
				std::max(desc.halfExtent.y, minShapeSize),
				std::max(desc.halfExtent.z, minShapeSize)
			};
		}
	}

	auto& shapes = Physics::get()->backend().shapes();
	_shape = shapes.acquire(desc);

	const auto universe = _owner->getUniverseTransform();
	const auto rotation = universe.rotator.into();

	_body = world->createBody(
		BodyDesc {
			.shape = _shape,
			.motion = MotionType::eStatic,
			.layer = ObjectLayer::eStatic,
			.tier = BodyTier::eProxy,
			.position = math::WorldPosition {
				math::dvec3 { universe.location.into().x, universe.location.into().y, universe.location.into().z }
			},
			.rotation = math::fquaternion { rotation._quat.x, rotation._quat.y, rotation._quat.z, rotation._quat.w }
		}
	);
}

void BoxShapeCollisionModel::update(ref<PhysicsSceneSystem> system_) {

	auto world = system_.world();
	if (not world.has_value() || not _body.valid()) {
		return;
	}

	const auto universe = _owner->getUniverseTransform();
	const auto rotation = universe.rotator.into();
	world->setTransform(
		_body,
		math::WorldPosition { math::dvec3 { universe.location.into().x, universe.location.into().y, universe.location.into().z } },
		math::fquaternion { rotation._quat.x, rotation._quat.y, rotation._quat.z, rotation._quat.w },
		true
	);
}

void BoxShapeCollisionModel::readback(ref<PhysicsSceneSystem> system_) {

	const auto origin = owner();
	auto world = system_.world();
	if (origin == nullptr || not world.has_value() || not _body.valid()) {
		return;
	}

	const auto transform = world->transform(_body);
	const auto& p = transform.first.asDouble();
	const auto& q = transform.second._quat;

	// shortcut: narrows the double world position to the float component location, upgrade with W07.2
	origin->setRelativeLocationAndRotator(
		math::Location { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) },
		math::Rotator { math::fquaternion { q.x, q.y, q.z, q.w } }
	);
}

void BoxShapeCollisionModel::destroy(ref<PhysicsSceneSystem> system_) {

	auto world = system_.world();
	if (world.has_value() && _body.valid()) {
		world->destroyBody(_body);
	}
	_body = BodyHandle {};

	if (_shape != ShapeHandle {}) {
		Physics::get()->backend().shapes().release(_shape);
		_shape = ShapeHandle {};
	}

	_owner = nullptr;
}
