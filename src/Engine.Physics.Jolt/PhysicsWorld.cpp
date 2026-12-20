#include <Jolt/Jolt.h>

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/PhysicsSystem.h>

/**/

#include <Engine.Common/__macro.hpp>

#include "ContactBuffers.hpp"
#include "FiberJobSystem.hpp"
#include "LayerHooks.hpp"
#include "Listeners.hpp"
#include "PhysicsTempAllocator.hpp"
#include "ShapeFactoryState.hpp"

/**/

#include "PhysicsBackend.hpp"
#include "PhysicsWorld.hpp"
#include "ShapeFactory.hpp"

/**/

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;
import Engine.Physics;
import Engine.Scheduler;
import std;

using namespace hg::engine::physics;
using namespace hg;

namespace {
	[[nodiscard]] u32 workerCount() noexcept;

	[[nodiscard]] JPH::RVec3 toJolt(ref<const math::WorldPosition> position_, ref<const math::WorldPosition> origin_);

	[[nodiscard]] math::WorldPosition fromJolt(JPH::RVec3Arg position_, ref<const math::WorldPosition> origin_);

	[[nodiscard]] JPH::EMotionType motionOf(ref<const BodyDesc> desc_);

	[[nodiscard]] math::fvec3 toFvec3(JPH::Vec3Arg vector_);

	[[nodiscard]] JPH::Quat toJolt(ref<const math::fquaternion> rotation_);

	[[nodiscard]] JPH::Vec3 toJolt(ref<const math::fvec3> vector_);
}

struct PhysicsWorld::State {
	State(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_) :
		backend(backend_),
		origin(desc_.origin),
		limits(desc_.limits),
		temp(desc_.limits.tempBlockBytes()),
		optIn(desc_.limits.maxBodies, 0u),
		contacts(workerCount(), desc_.limits.maxContactEventsPerStep),
		// A body flips at most once per step per direction; twice maxBodies per slot cannot overflow.
		activations(workerCount(), 2u * desc_.limits.maxBodies),
		contactListener(optIn, contacts),
		activationListener(activations) {
		system.Init(
			limits.maxBodies,
			limits.maxBodyMutexes,
			limits.maxBodyPairs,
			limits.maxContactConstraints,
			hooks.getInterface<BroadPhaseLayerImpl>(),
			hooks.getInterface<ObjectVsBroadPhaseLayerFilterImpl>(),
			hooks.getInterface<ObjectLayerPairFilterImpl>()
		);
		system.SetContactListener(&contactListener);
		system.SetBodyActivationListener(&activationListener);
	}

public:
	ref<PhysicsBackend> backend;
	math::WorldPosition origin;
	PhysicsWorldLimits limits;
	u32 liveBodies = 0u;
	JphPhysicsSystemHooks hooks = JphPhysicsSystemHooks {};
	PhysicsTempAllocator temp;
	JPH::PhysicsSystem system = JPH::PhysicsSystem {};
	u64 stepCounter = 0uLL;
	/** Contact-event opt-in per body index; written by `createBody`, never cleared, read during `Update` only. */
	Vector<u8> optIn;
	ContactBuffers<ContactRecord> contacts;
	ContactBuffers<ActivationRecord> activations;
	ContactListenerImpl contactListener;
	ActivationListenerImpl activationListener;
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
		toJolt(desc_.rotation),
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
	_state->optIn[id.GetIndex()] = desc_.contactEvents ? 1u : 0u;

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

	_state->system.GetBodyInterface().SetPositionAndRotationWhenChanged(
		JPH::BodyID { body_.bits },
		toJolt(position_, _state->origin),
		toJolt(rotation_),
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

void PhysicsWorld::drainEvents(ref<PhysicsEvents> out_) {

	auto& state = *_state;

	out_.records.clear();
	auto activations = Vector<ActivationRecord> {};
	out_.overflowCount = state.contacts.drain(out_.records);
	::hg::assertrt(state.activations.drain(activations) == 0uLL);

	// Points were stored origin-relative; they get their world position here, through the helper of `transform`.
	// An `eRemoved` record has no point and keeps `WorldPosition {}`.
	for (auto& record : out_.records) {
		if (record.kind == ContactKind::eRemoved) {
			continue;
		}
		const auto& relative = record.point.asDouble();
		record.point = fromJolt(
			JPH::RVec3 { static_cast<JPH::Real>(relative.x), static_cast<JPH::Real>(relative.y), static_cast<JPH::Real>(relative.z) },
			state.origin
		);
	}

	// Sleep rule: Jolt reports the removal one step after the pair fell asleep; a removal with an active or destroyed body is real.
	const auto& bodies = state.system.GetBodyInterface();
	const auto resting = [&](const BodyHandle body_) {
		const auto id = JPH::BodyID { body_.bits };
		return alive(body_) && (bodies.GetMotionType(id) == JPH::EMotionType::Static || not bodies.IsActive(id));
	};
	std::erase_if(
		out_.records,
		[&](ref<const ContactRecord> record_) {
			return record_.kind == ContactKind::eRemoved && resting(record_.a) && resting(record_.b);
		}
	);

	// Drain runs in the creation context, so `alive` holds its context contract.
	for (auto& record : out_.records) {
		record.aDestroyed = not alive(record.a);
		record.bDestroyed = not alive(record.b);
	}

	// Total order on the record content: (kind, a, b, point x/y/z bits, normal x/y/z bits); floats compare as their bit patterns.
	const auto key = [](ref<const ContactRecord> record_) {
		const auto& point = record_.point.asDouble();
		return std::make_tuple(
			record_.kind,
			record_.a.bits,
			record_.b.bits,
			std::bit_cast<u64>(point.x),
			std::bit_cast<u64>(point.y),
			std::bit_cast<u64>(point.z),
			std::bit_cast<u32>(record_.normal.x),
			std::bit_cast<u32>(record_.normal.y),
			std::bit_cast<u32>(record_.normal.z)
		);
	};
	std::ranges::sort(out_.records, [&](ref<const ContactRecord> l_, ref<const ContactRecord> r_) { return key(l_) < key(r_); });

	// The cap of a batch; the writer slots only bound memory.
	if (out_.records.size() > state.limits.maxContactEventsPerStep) {
		out_.overflowCount += out_.records.size() - state.limits.maxContactEventsPerStep;
		out_.records.resize(state.limits.maxContactEventsPerStep);
	}

	out_.epoch = ++state.stepCounter;

	if (out_.overflowCount > 0uLL) {
		IM_CORE_WARNF(
			"Physics events: {} records were dropped in step {} (cap {} per step).",
			out_.overflowCount,
			out_.epoch,
			state.limits.maxContactEventsPerStep
		);
	}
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

Opt<RayHit> PhysicsWorld::rayCast(ref<const math::WorldPosition> from_, ref<const math::fvec3> delta_) const {
	::hg::assertrt(delta_.x != 0.F || delta_.y != 0.F || delta_.z != 0.F);

	const auto start = toJolt(from_, _state->origin);
	const auto ray = JPH::RRayCast { start, toJolt(delta_) };

	auto result = JPH::RayCastResult {};
	if (not _state->system.GetNarrowPhaseQuery().CastRay(ray, result)) {
		return None;
	}

	const auto point = ray.GetPointOnRay(result.mFraction);

	// The body may have been destroyed since the cast; the read lock fails then and the ray counts as a miss.
	const auto lock = JPH::BodyLockRead { _state->system.GetBodyLockInterface(), result.mBodyID };
	if (not lock.Succeeded()) {
		return None;
	}

	return RayHit {
		BodyHandle { result.mBodyID.GetIndexAndSequenceNumber() },
		fromJolt(point, _state->origin),
		toFvec3(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point)),
		result.mFraction
	};
}

Opt<ShapeCastHit> PhysicsWorld::shapeCast(
	ShapeHandle shape_,
	ref<const math::WorldPosition> from_,
	ref<const math::fquaternion> rotation_,
	ref<const math::fvec3> delta_
) const {

	::hg::assertrt(delta_.x != 0.F || delta_.y != 0.F || delta_.z != 0.F);

	ref<const ShapeFactory> shapes = _state->backend.shapes();
	const auto shape = shapes._state->shapeOf(shape_);
	::hg::assertrt(shape != nullptr);

	const auto start = toJolt(from_, _state->origin);
	const auto cast = JPH::RShapeCast::sFromWorldTransform(
		shape,
		JPH::Vec3::sReplicate(1.F),
		JPH::RMat44::sRotationTranslation(toJolt(rotation_), start),
		toJolt(delta_)
	);

	// Contact points come back relative to the base offset, which keeps them precise far from the world origin.
	auto collector = JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> {};
	_state->system.GetNarrowPhaseQuery().CastShape(cast, JPH::ShapeCastSettings {}, start, collector);
	if (not collector.HadHit()) {
		return None;
	}

	const auto& hit = collector.mHit;
	return ShapeCastHit {
		BodyHandle { hit.mBodyID2.GetIndexAndSequenceNumber() },
		fromJolt(start + hit.mContactPointOn2, _state->origin),
		toFvec3(-hit.mPenetrationAxis.Normalized()),
		hit.mFraction
	};
}

void PhysicsWorld::overlap(
	ShapeHandle shape_,
	ref<const math::WorldPosition> position_,
	ref<const math::fquaternion> rotation_,
	ref<Vector<BodyHandle>> out_
) const {

	out_.clear();

	ref<const ShapeFactory> shapes = _state->backend.shapes();
	const auto shape = shapes._state->shapeOf(shape_);
	::hg::assertrt(shape != nullptr);

	const auto position = toJolt(position_, _state->origin);
	auto collector = JPH::ClosestHitPerBodyCollisionCollector<JPH::CollideShapeCollector> {};
	_state->system.GetNarrowPhaseQuery().CollideShape(
		shape,
		JPH::Vec3::sReplicate(1.F),
		JPH::RMat44::sRotationTranslation(toJolt(rotation_), position).PreTranslated(shape->GetCenterOfMass()),
		JPH::CollideShapeSettings {},
		position,
		collector
	);

	for (const auto& hit : collector.mHits) {
		out_.push_back(BodyHandle { hit.mBodyID2.GetIndexAndSequenceNumber() });
	}
}

/**/

namespace {
	u32 workerCount() noexcept {
		const auto scheduler = engine::Scheduler::get();
		return scheduler.has_value() ? static_cast<u32>(scheduler.value().getWorkerCount()) : 0u;
	}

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

	math::fvec3 toFvec3(JPH::Vec3Arg vector_) {
		return math::fvec3 { vector_.GetX(), vector_.GetY(), vector_.GetZ() };
	}

	JPH::Quat toJolt(ref<const math::fquaternion> rotation_) {
		return JPH::Quat { rotation_._quat.x, rotation_._quat.y, rotation_._quat.z, rotation_._quat.w };
	}

	JPH::Vec3 toJolt(ref<const math::fvec3> vector_) {
		return JPH::Vec3 { vector_.x, vector_.y, vector_.z };
	}
}
