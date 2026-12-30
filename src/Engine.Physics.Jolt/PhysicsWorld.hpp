#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import std;
#endif

namespace hg::engine::physics {
	class PhysicsBackend;
}

namespace hg::engine::physics {
	/**
	 * One simulated world; create it through `PhysicsBackend::makeWorld` and drop it before the backend is destroyed.
	 *
	 * Creation, destruction and transform access belong to the creation context, `step` to the stepping context;
	 * they must not overlap. `step` may resume on another worker between fiber suspensions:
	 * Jolt locks with fiber mutexes (vendor/jolt/jolt.patch), so the state has no thread affinity.
	 *
	 * Queries belong to the query context: they may run concurrently with each other and with creation, destruction and
	 * `setTransform` (those use the locking body interface), but never with `step`. `shapeCast` and `overlap` read the
	 * `ShapeFactory` and must not overlap shape acquire or release.
	 */
	class PhysicsWorld {
	public:
		struct State;

	public:
		PhysicsWorld(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_);

		PhysicsWorld(mref<PhysicsWorld>) = delete;

		PhysicsWorld(ref<const PhysicsWorld>) = delete;

		~PhysicsWorld();

	private:
		UniquePtr<State> _state;

	public:
		/** Panics when `limits.maxBodies` bodies are alive. */
		[[nodiscard]] BodyHandle createBody(ref<const BodyDesc> desc_);

		void destroyBody(const BodyHandle body_);

		/** No-op when position and rotation are unchanged. */
		void setTransform(
			const BodyHandle body_,
			ref<const math::WorldPosition> position_,
			ref<const math::fquaternion> rotation_,
			const bool activate_
		);

		/**
		 * Queues a tier switch for the start of the next `step`; the last request per body wins and the handle stays valid.
		 * Same calling contract as `createBody` / `destroyBody` (between steps). The body needs `allowTierSwitch` (`assertrt`)
		 * and its `motion` stays the ceiling (a kinematic body never turns dynamic). Bodies leaving `eFrozen` in one boundary
		 * are re-added as one batch. Switch bodies that are awake: a body that leaves while its pair sleeps may produce no `eRemoved`.
		 */
		void requestTier(const BodyHandle body_, const BodyTier tier_);

		/** Panics when the backend is stopped or a body pair / contact limit overflows; `collisionSteps_` must be positive. */
		void step(const float deltaSeconds_, const u32 collisionSteps_);

	public:
		[[nodiscard]] ref<const math::WorldPosition> origin() const noexcept;

		[[nodiscard]] std::pair<math::WorldPosition, math::fquaternion> transform(const BodyHandle body_) const;

		/** The applied tier: a queued request shows after the next `step`. */
		[[nodiscard]] BodyTier tier(const BodyHandle body_) const;

		[[nodiscard]] bool alive(const BodyHandle body_) const noexcept;

		/**
		 * Seals the contact records of the last `step` into `out_`: merged over all writer slots, sorted by
		 * `(kind, a, b, point, normal)` and with `a < b`; `epoch` counts the drains of this world. Dropped records are
		 * summed into `overflowCount` and logged once; the batch holds at most `maxContactEventsPerStep` records.
		 * A body that fell asleep keeps its contacts, so its `eRemoved` is dropped;
		 * a frozen body is not asleep, its `eRemoved` is delivered.
		 * Belongs to the creation context, after `step` returned: that is also the context `alive` needs for the
		 * `aDestroyed` / `bDestroyed` tombstones.
		 */
		void drainEvents(ref<PhysicsEvents> out_);

		/** Active or newly asleep bodies at the last `drainEvents`; valid until the next `drainEvents` or `destroyBody`. */
		[[nodiscard]] std::span<const BodyHandle> movedBodies() const noexcept;

		[[nodiscard]] bool hasMoved(const BodyHandle body_) const noexcept;

	public:
		/**
		 * Casts a ray from `from_` along `delta_` (the ray ends at `from_ + delta_`) and returns the closest hit.
		 * `fraction` is the share of `delta_` travelled; `normal` is the unit surface normal, pointing against the ray on a front face.
		 * A ray starting inside a convex body hits at fraction 0 with the outward normal of the nearest face.
		 * A zero `delta_` is a code error; use `overlap` for no motion. Must not run during `step`; `eFrozen` bodies are invisible.
		 */
		[[nodiscard]] Opt<RayHit> rayCast(ref<const math::WorldPosition> from_, ref<const math::fvec3> delta_) const;

		/**
		 * Sweeps a shape from `from_` with `rotation_` along `delta_` and returns the closest hit.
		 * `point` lies on the hit body, `fraction` is the share of `delta_` the shape moves before the contact,
		 * `normal` is the unit contact normal pointing from the hit body toward the caster.
		 * Back faces are ignored: a shape that starts overlapping and moves outward reports no hit, moving inward reports fraction 0.
		 * A zero `delta_` or a stale `ShapeHandle` is a code error; use `overlap` for no motion.
		 * Must not run during `step`; `eFrozen` bodies are invisible.
		 */
		[[nodiscard]] Opt<ShapeCastHit> shapeCast(
			const ShapeHandle shape_,
			ref<const math::WorldPosition> from_,
			ref<const math::fquaternion> rotation_,
			ref<const math::fvec3> delta_
		) const;

		/**
		 * Clears `out_`, then appends every body that overlaps the shape placed at `position_` with `rotation_`.
		 * Each body appears once; the order is the backend's broad-phase order and not deterministic.
		 * A stale `ShapeHandle` is a code error. Must not run during `step`; `eFrozen` bodies are invisible.
		 */
		void overlap(
			const ShapeHandle shape_,
			ref<const math::WorldPosition> position_,
			ref<const math::fquaternion> rotation_,
			ref<Vector<BodyHandle>> out_
		) const;
	};
}
