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
#include "SleepMark.hpp"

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

	/** Panics on a limit that would size Jolt wrongly; returns the limits unchanged. */
	[[nodiscard]] PhysicsWorldLimits validated(const PhysicsWorldLimits limits_);

	[[nodiscard]] JPH::RVec3 toJolt(ref<const math::WorldPosition> position_, ref<const math::WorldPosition> origin_);

	[[nodiscard]] math::WorldPosition fromJolt(JPH::RVec3Arg position_, ref<const math::WorldPosition> origin_);

	void applyTierRequests(ref<PhysicsWorld::State> state_);

	[[nodiscard]] JPH::EMotionType motionOf(const MotionType motion_, const BodyTier tier_);

	[[nodiscard]] math::fvec3 toFvec3(JPH::Vec3Arg vector_);

	[[nodiscard]] JPH::Quat toJolt(ref<const math::fquaternion> rotation_);

	[[nodiscard]] JPH::Vec3 toJolt(ref<const math::fvec3> vector_);

	/** What `requestTier` needs per body index: the motion ceiling, the applied tier and the switch opt-in. */
	struct BodyTierState {
		MotionType motion = MotionType::eStatic;
		BodyTier tier = BodyTier::eProxy;
		bool allowSwitch = false;
	};
}

struct PhysicsWorld::State {
	State(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_) :
		backend(backend_),
		origin(desc_.origin),
		limits(validated(desc_.limits)),
		temp(desc_.limits.tempBlockBytes()),
		live(desc_.limits.maxBodies),
		tiers(desc_.limits.maxBodies),
		optIn(desc_.limits.maxBodies, 0u),
		contacts(workerCount(), desc_.limits.maxContactEventsPerStep),
		contactListener(optIn, contacts),
		marks(desc_.limits.maxBodies, 0u),
		sleepMarks(desc_.limits.maxBodies, SleepMark::eNone),
		sleepers(workerCount(), desc_.limits.maxBodies),
		activationListener(sleepMarks, sleepers) {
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

	JphPhysicsSystemHooks hooks = JphPhysicsSystemHooks {};
	PhysicsTempAllocator temp;
	JPH::PhysicsSystem system = JPH::PhysicsSystem {};

	u32 liveBodies = 0u;
	/** Bodies that exist but are outside the broad phase. */
	u32 frozenBodies = 0u;
	/** Handle of the living body per body index, `invalidBody` is none; written by `createBody` and `destroyBody`. */
	Vector<BodyHandle> live;

	/** Tier state per body index; written by `createBody` and the step boundary, read by `tier` and `requestTier`. */
	Vector<BodyTierState> tiers;
	/** Pending `requestTier` calls by handle bits, the last request of a body wins; applied at the start of `step`. */
	DenseMap<u32, BodyTier> requests;

	u64 stepCounter = 0uLL;
	/** Contact-event opt-in per body index; written by `createBody`, never cleared, read during `Update` only. */
	Vector<u8> optIn;
	ContactBuffers<ContactRecord> contacts;
	ContactListenerImpl contactListener;

	/** `drainCounter` of the last drain that listed the body, per body index; 0 is never. */
	Vector<u32> marks;
	u32 drainCounter = 1u;
	Vector<BodyHandle> moved;

	Vector<SleepMark> sleepMarks;
	/** Indices with a mark other than `eNone`, each once, so no slot can pass its cap of `maxBodies`. */
	ContactBuffers<u32> sleepers;
	Vector<u32> slept;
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

	if (desc_.layer != ObjectLayer::eStatic && desc_.layer != ObjectLayer::eMoving) {
		::hg::panic("PhysicsWorld::createBody() got a BodyDesc::layer outside ObjectLayer.");
	}

	::hg::assertrt(desc_.tier != BodyTier::eFrozen || desc_.allowTierSwitch);

	const auto shape = _state->backend.shapes()._state->shapeOf(desc_.shape);
	::hg::assertrt(shape != nullptr);

	const auto motion = motionOf(desc_.motion, desc_.tier);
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
	_state->tiers[id.GetIndex()] = BodyTierState { desc_.motion, desc_.tier, desc_.allowTierSwitch };
	_state->marks[id.GetIndex()] = 0u;

	const auto handle = BodyHandle { id.GetIndexAndSequenceNumber() };
	_state->live[id.GetIndex()] = handle;

	// A frozen body exists but stays out of the broad phase until a tier switch adds it.
	if (desc_.tier != BodyTier::eFrozen) {
		bodies.AddBody(
			id,
			motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate
		);
	} else {
		++_state->frozenBodies;
	}

	++_state->liveBodies;
	return handle;
}

void PhysicsWorld::destroyBody(const BodyHandle body_) {

	::hg::assertrt(alive(body_));

	auto& bodies = _state->system.GetBodyInterface();
	const auto id = JPH::BodyID { body_.bits };

	if (bodies.IsAdded(id)) {
		bodies.RemoveBody(id);
	} else {
		--_state->frozenBodies;
	}
	bodies.DestroyBody(id);
	_state->requests.erase(body_.bits);
	_state->live[id.GetIndex()] = invalidBody;

	// The index stays listed until the drain, so bodies that share it do not list it again.
	auto& sleepMark = _state->sleepMarks[id.GetIndex()];
	if (sleepMark == SleepMark::eAsleep) {
		sleepMark = SleepMark::eListed;
	}

	--_state->liveBodies;
}

void PhysicsWorld::setTransform(
	const BodyHandle body_,
	ref<const math::WorldPosition> position_,
	ref<const math::fquaternion> rotation_,
	const bool activate_
) {

	::hg::assertrt(alive(body_));

	_state->system.GetBodyInterface().SetPositionAndRotationWhenChanged(
		JPH::BodyID { body_.bits },
		toJolt(position_, _state->origin),
		toJolt(rotation_),
		activate_ ? JPH::EActivation::Activate : JPH::EActivation::DontActivate
	);
}

void PhysicsWorld::requestTier(const BodyHandle body_, const BodyTier tier_) {

	::hg::assertrt(alive(body_));
	::hg::assertrt(_state->tiers[JPH::BodyID { body_.bits }.GetIndex()].allowSwitch);

	_state->requests.insert_or_assign(body_.bits, tier_);
}

void PhysicsWorld::step(const float deltaSeconds_, const u32 collisionSteps_) {

	::hg::assertrt(collisionSteps_ > 0u);

	auto& jobs = _state->backend.jobSystem();

	applyTierRequests(*_state);

	_state->temp.beginStep();
	const auto error = _state->system.Update(deltaSeconds_, static_cast<int>(collisionSteps_), &_state->temp, &jobs);
	_state->temp.endStep();

	if (error == JPH::EPhysicsUpdateError::None) {
		return;
	}

	const auto& limits = _state->limits;
	const auto has = [&](const JPH::EPhysicsUpdateError flag_) { return (error & flag_) != JPH::EPhysicsUpdateError::None; };
	if (has(JPH::EPhysicsUpdateError::ManifoldCacheFull)) {
		::hg::panic(
			std::format(
				"PhysicsWorld::step() manifold cache is full; raise PhysicsWorldLimits::maxContactConstraints ({}).",
				limits.maxContactConstraints
			)
		);
	}
	if (has(JPH::EPhysicsUpdateError::BodyPairCacheFull)) {
		::hg::panic(
			std::format(
				"PhysicsWorld::step() body pair cache is full; raise PhysicsWorldLimits::maxBodyPairs ({}).",
				limits.maxBodyPairs
			)
		);
	}
	if (has(JPH::EPhysicsUpdateError::ContactConstraintsFull)) {
		::hg::panic(
			std::format(
				"PhysicsWorld::step() contact constraints are full; raise PhysicsWorldLimits::maxContactConstraints ({}).",
				limits.maxContactConstraints
			)
		);
	}
	::hg::panic("PhysicsWorld::step() failed with an unknown update error.");
}

ref<const math::WorldPosition> PhysicsWorld::origin() const noexcept {
	return _state->origin;
}

std::pair<math::WorldPosition, math::fquaternion> PhysicsWorld::transform(const BodyHandle body_) const {

	::hg::assertrt(alive(body_));

	const auto& bodies = _state->system.GetBodyInterface();
	const auto id = JPH::BodyID { body_.bits };

	const auto rotation = bodies.GetRotation(id);
	return {
		fromJolt(bodies.GetPosition(id), _state->origin),
		math::fquaternion { rotation.GetX(), rotation.GetY(), rotation.GetZ(), rotation.GetW() }
	};
}

BodyTier PhysicsWorld::tier(const BodyHandle body_) const {

	::hg::assertrt(alive(body_));

	return _state->tiers[JPH::BodyID { body_.bits }.GetIndex()].tier;
}

bool PhysicsWorld::alive(const BodyHandle body_) const noexcept {

	// The handle holds the sequence number, so a recycled index does not revive an old one.
	const auto index = body_.bits & JPH::BodyID::cMaxBodyIndex;
	return body_.valid() && index < _state->live.size() && _state->live[index] == body_;
}

void PhysicsWorld::drainEvents(ref<PhysicsEvents> out_) {

	auto& state = *_state;

	out_.records.clear();
	out_.overflowCount = state.contacts.drain(out_.records);

	auto active = JPH::BodyIDVector {};
	state.system.GetActiveBodies(JPH::EBodyType::RigidBody, active);
	state.moved.clear();
	++state.drainCounter;
	const auto list = [&](const BodyHandle body_) {
		auto& mark = state.marks[JPH::BodyID { body_.bits }.GetIndex()];
		if (mark != state.drainCounter) {
			mark = state.drainCounter;
			state.moved.push_back(body_);
		}
	};
	for (const auto id : active) {
		list(BodyHandle { id.GetIndexAndSequenceNumber() });
	}

	// A body that fell asleep since the last drain is no longer active but may still have moved.
	state.slept.clear();
	if (state.sleepers.drain(state.slept) != 0uLL) {
		::hg::panic("PhysicsWorld::drainEvents() lost a body that fell asleep; a body index was listed twice.");
	}

	for (const auto index : state.slept) {
		if (std::exchange(state.sleepMarks[index], SleepMark::eNone) == SleepMark::eAsleep) {
			list(state.live[index]);
		}
	}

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
	const auto& lockInterface = state.system.GetBodyLockInterfaceNoLock();
	const auto resting = [&](const BodyHandle body_) {
		const auto body = lockInterface.TryGetBody(JPH::BodyID { body_.bits });
		// A body outside the broad phase (frozen) is not at rest: its pairs ended, so the removal is real.
		return body != nullptr && body->IsInBroadPhase() && (body->IsStatic() || not body->IsActive());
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

std::span<const BodyHandle> PhysicsWorld::movedBodies() const noexcept {
	return _state->moved;
}

bool PhysicsWorld::hasMoved(const BodyHandle body_) const noexcept {
	return alive(body_) && _state->marks[JPH::BodyID { body_.bits }.GetIndex()] == _state->drainCounter;
}

Opt<RayHit> PhysicsWorld::rayCast(ref<const math::WorldPosition> from_, ref<const math::fvec3> delta_) const {
	if (delta_.x == 0.F && delta_.y == 0.F && delta_.z == 0.F) {
		::hg::panic("PhysicsWorld: a cast needs a non-zero delta.");
	}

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
	const ShapeHandle shape_,
	ref<const math::WorldPosition> from_,
	ref<const math::fquaternion> rotation_,
	ref<const math::fvec3> delta_
) const {

	if (delta_.x == 0.F && delta_.y == 0.F && delta_.z == 0.F) {
		::hg::panic("PhysicsWorld: a cast needs a non-zero delta.");
	}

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
	const ShapeHandle shape_,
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

	PhysicsWorldLimits validated(const PhysicsWorldLimits limits_) {
		if (limits_.maxBodies < 1u || limits_.maxBodies > JPH::PhysicsSystem::cMaxBodiesLimit) {
			::hg::panic("PhysicsWorldLimits::maxBodies must be in [1, Jolt's maximum body count].");
		}
		if (limits_.maxBodyPairs == 0u) {
			::hg::panic("PhysicsWorldLimits::maxBodyPairs must not be zero.");
		}
		if (limits_.maxContactConstraints == 0u) {
			::hg::panic("PhysicsWorldLimits::maxContactConstraints must not be zero.");
		}
		if (limits_.maxContactEventsPerStep == 0u) {
			::hg::panic("PhysicsWorldLimits::maxContactEventsPerStep must not be zero.");
		}
		return limits_;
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

	void applyTierRequests(ref<PhysicsWorld::State> state_) {

		auto& bodies = state_.system.GetBodyInterface();
		auto thaw = Vector<JPH::BodyID> {};

		for (const auto& [bits, target] : state_.requests) {
			const auto id = JPH::BodyID { bits };

			// Destroyed after the request; `destroyBody` also erases, this guards a recycled slot.
			if (state_.system.GetBodyLockInterfaceNoLock().TryGetBody(id) == nullptr) {
				continue;
			}

			auto& tierState = state_.tiers[id.GetIndex()];
			const auto from = tierState.tier;
			if (from == target) {
				continue;
			}

			tierState.tier = target;

			if (target == BodyTier::eFrozen) {
				// shortcut: a body frozen while its pair is asleep may get no eRemoved, upgrade when a caller freezes sleeping bodies
				bodies.RemoveBody(id);
				++state_.frozenBodies;
				continue;
			}

			// Same ceiling as `createBody`; a frozen body is not added yet, so the motion is set before the add.
			// A body outside the broad phase cannot be activated; `AddBodiesFinalize` does it for the thawing ones.
			const auto motion = motionOf(tierState.motion, target);
			const auto activation = motion == JPH::EMotionType::Static || from == BodyTier::eFrozen ? JPH::EActivation::DontActivate :
				JPH::EActivation::Activate;
			bodies.SetMotionType(id, motion, activation);

			if (from == BodyTier::eFrozen) {
				--state_.frozenBodies;
				thaw.push_back(id);
			}
		}
		state_.requests.clear();

		if (thaw.empty()) {
			return;
		}

		// Single `AddBody` calls cost 64 ms more on the next step at 10k bodies; one batch for the whole boundary.
		// Invariant only: `createBody` already panics at `maxBodies`.
		::hg::assertrt(state_.liveBodies - state_.frozenBodies <= state_.limits.maxBodies);
		const auto count = static_cast<int>(thaw.size());
		const auto addState = bodies.AddBodiesPrepare(thaw.data(), count);
		bodies.AddBodiesFinalize(thaw.data(), count, addState, JPH::EActivation::Activate);
	}

	JPH::EMotionType motionOf(const MotionType motion_, const BodyTier tier_) {
		switch (motion_) {
			case MotionType::eStatic: return JPH::EMotionType::Static;
			case MotionType::eKinematic: return JPH::EMotionType::Kinematic;
			case MotionType::eDynamic: return tier_ == BodyTier::eFull ? JPH::EMotionType::Dynamic : JPH::EMotionType::Kinematic;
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
