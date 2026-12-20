#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/PhysicsSystem.h>

/**/

#include "FiberJobSystem.hpp"
#include "LayerHooks.hpp"
#include "PhysicsTempAllocator.hpp"
#include "ShapeFactoryState.hpp"

/**/

#include "PhysicsBackend.hpp"
#include "PhysicsWorld.hpp"
#include "ShapeFactory.hpp"

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Physics;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace {
	[[nodiscard]] JPH::RVec3 toJolt(ref<const math::WorldPosition> position_, ref<const math::WorldPosition> origin_);

	[[nodiscard]] math::WorldPosition fromJolt(JPH::RVec3Arg position_, ref<const math::WorldPosition> origin_);

	[[nodiscard]] JPH::EMotionType motionOf(ref<const BodyDesc> desc_);
}

struct PhysicsWorld::State {
	State(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_) :
		backend(backend_),
		origin(desc_.origin),
		limits(desc_.limits),
		temp(desc_.limits.tempBlockBytes()) {
		system.Init(
			limits.maxBodies,
			limits.maxBodyMutexes,
			limits.maxBodyPairs,
			limits.maxContactConstraints,
			hooks.getInterface<BroadPhaseLayerImpl>(),
			hooks.getInterface<ObjectVsBroadPhaseLayerFilterImpl>(),
			hooks.getInterface<ObjectLayerPairFilterImpl>()
		);
	}

public:
	ref<PhysicsBackend> backend;
	math::WorldPosition origin;
	PhysicsWorldLimits limits;
	u32 liveBodies = 0u;
	JphPhysicsSystemHooks hooks = JphPhysicsSystemHooks {};
	PhysicsTempAllocator temp;
	JPH::PhysicsSystem system = JPH::PhysicsSystem {};
};

PhysicsWorld::PhysicsWorld(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_) :
	_state(make_uptr<State>(backend_, desc_)) {
	++_state->backend._liveWorlds;
}

PhysicsWorld::~PhysicsWorld() {
	--_state->backend._liveWorlds;
}

BodyHandle PhysicsWorld::createBody(ref<const BodyDesc> desc_) {

	// Jolt's broad phase pool holds twice maxBodies nodes; stop before it runs dry.
	if (_state->liveBodies >= _state->limits.maxBodies) {
		::hg::panic("PhysicsWorld::createBody() exceeds PhysicsWorldLimits::maxBodies.");
	}

	::hg::assertrt(desc_.tier != BodyTier::eFrozen || desc_.allowTierSwitch);

	const auto shape = _state->backend.shapes()._state->shapeOf(desc_.shape);
	::hg::assertrt(shape != nullptr);

	const auto motion = motionOf(desc_);
	auto settings = JPH::BodyCreationSettings {
		shape,
		toJolt(desc_.position, _state->origin),
		JPH::Quat {
			desc_.rotation._quat.x, desc_.rotation._quat.y, desc_.rotation._quat.z, desc_.rotation._quat.w
		},
		motion,
		static_cast<JPH::ObjectLayer>(desc_.layer)
	};
	settings.mAllowDynamicOrKinematic = desc_.allowTierSwitch;
	if (desc_.mass > 0.F) {
		settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
		settings.mMassPropertiesOverride.mMass = desc_.mass;
	}

	auto& bodies = _state->system.GetBodyInterface();
	const auto body = bodies.CreateBody(settings);
	if (body == nullptr) {
		::hg::panic("PhysicsWorld::createBody() ran out of bodies.");
	}
	const auto id = body->GetID();

	// A frozen body exists but stays out of the broad phase until a tier switch adds it.
	if (desc_.tier != BodyTier::eFrozen) {
		bodies.AddBody(
			id,
			motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate
		);
	}

	++_state->liveBodies;
	return BodyHandle { id.GetIndexAndSequenceNumber() };
}

void PhysicsWorld::destroyBody(BodyHandle body_) {

	::hg::assertrt(alive(body_));

	auto& bodies = _state->system.GetBodyInterface();
	const auto id = JPH::BodyID { body_.bits };

	if (bodies.IsAdded(id)) {
		bodies.RemoveBody(id);
	}
	bodies.DestroyBody(id);

	--_state->liveBodies;
}

void PhysicsWorld::setTransform(
	BodyHandle body_,
	ref<const math::WorldPosition> position_,
	ref<const math::fquaternion> rotation_,
	bool activate_
) {

	::hg::assertrt(alive(body_));

	_state->system.GetBodyInterface().SetPositionAndRotation(
		JPH::BodyID { body_.bits },
		toJolt(position_, _state->origin),
		JPH::Quat { rotation_._quat.x, rotation_._quat.y, rotation_._quat.z, rotation_._quat.w },
		activate_ ? JPH::EActivation::Activate : JPH::EActivation::DontActivate
	);
}

void PhysicsWorld::step(float deltaSeconds_, u32 collisionSteps_) {

	::hg::assertrt(collisionSteps_ > 0u);

	// Panics when the backend is stopped.
	auto& jobs = _state->backend.jobSystem();

	_state->temp.beginStep();
	const auto error = _state->system.Update(deltaSeconds_, static_cast<int>(collisionSteps_), &_state->temp, &jobs);
	_state->temp.endStep();

	if (error == JPH::EPhysicsUpdateError::None) {
		return;
	}

	const auto& limits = _state->limits;
	if ((error & JPH::EPhysicsUpdateError::BodyPairCacheFull) != JPH::EPhysicsUpdateError::None) {
		::hg::panic(std::format("PhysicsWorld::step() exceeded PhysicsWorldLimits::maxBodyPairs ({}).", limits.maxBodyPairs));
	}
	::hg::panic(
		std::format("PhysicsWorld::step() exceeded PhysicsWorldLimits::maxContactConstraints ({}).", limits.maxContactConstraints)
	);
}

ref<const math::WorldPosition> PhysicsWorld::origin() const noexcept {
	return _state->origin;
}

std::pair<math::WorldPosition, math::fquaternion> PhysicsWorld::transform(BodyHandle body_) const {

	::hg::assertrt(alive(body_));

	const auto& bodies = _state->system.GetBodyInterface();
	const auto id = JPH::BodyID { body_.bits };

	const auto rotation = bodies.GetRotation(id);
	return {
		fromJolt(bodies.GetPosition(id), _state->origin),
		math::fquaternion { rotation.GetX(), rotation.GetY(), rotation.GetZ(), rotation.GetW() }
	};
}

bool PhysicsWorld::alive(BodyHandle body_) const noexcept {

	// Bit 31 is never set in a Jolt id, and its BodyID constructor asserts on it.
	if (not body_.valid() || (body_.bits & 0x80000000u) != 0u) {
		return false;
	}

	// Jolt compares index and sequence number, so a recycled index does not revive an old handle.
	return _state->system.GetBodyLockInterfaceNoLock().TryGetBody(JPH::BodyID { body_.bits }) != nullptr;
}

/**/

namespace {
	JPH::RVec3 toJolt(ref<const math::WorldPosition> position_, ref<const math::WorldPosition> origin_) {
		#if defined(JPH_DOUBLE_PRECISION)
		const auto offset = position_.asDouble() - origin_.asDouble();
		return JPH::RVec3 { offset.x, offset.y, offset.z };
		#else
		const auto offset = position_.relativeTo(origin_);
		return JPH::RVec3 { offset.x, offset.y, offset.z };
		#endif
	}

	math::WorldPosition fromJolt(JPH::RVec3Arg position_, ref<const math::WorldPosition> origin_) {
		return origin_ + math::dvec3 { position_.GetX(), position_.GetY(), position_.GetZ() };
	}

	JPH::EMotionType motionOf(ref<const BodyDesc> desc_) {
		switch (desc_.motion) {
			case MotionType::eStatic: return JPH::EMotionType::Static;
			case MotionType::eKinematic: return JPH::EMotionType::Kinematic;
			case MotionType::eDynamic: return desc_.tier == BodyTier::eFull ? JPH::EMotionType::Dynamic : JPH::EMotionType::Kinematic;
		}
		::hg::panic("motionOf() got an unknown MotionType.");
	}
}
