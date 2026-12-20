#include "PhysicsQueryService.hpp"

using namespace hg::engine::physics;
using namespace hg;

PhysicsQueryService::PhysicsQueryService(ref<PhysicsSceneSystem> scene_) noexcept :
	_scene(&scene_) {}

Opt<RayHit> PhysicsQueryService::rayCast(ref<const math::WorldPosition> from_, ref<const math::fvec3> delta_) const {

	auto world = _scene->world();
	if (not world.has_value()) {
		return None;
	}

	return world->rayCast(from_, delta_);
}

Opt<ShapeCastHit> PhysicsQueryService::shapeCast(
	const ShapeHandle shape_,
	ref<const math::WorldPosition> from_,
	ref<const math::fquaternion> rotation_,
	ref<const math::fvec3> delta_
) const {

	auto world = _scene->world();
	if (not world.has_value()) {
		return None;
	}

	return world->shapeCast(shape_, from_, rotation_, delta_);
}

void PhysicsQueryService::overlap(
	const ShapeHandle shape_,
	ref<const math::WorldPosition> position_,
	ref<const math::fquaternion> rotation_,
	ref<Vector<BodyHandle>> out_
) const {

	auto world = _scene->world();
	if (not world.has_value()) {
		out_.clear();
		return;
	}

	world->overlap(shape_, position_, rotation_, out_);
}
