#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
#endif

namespace hg::engine::physics {
	class PhysicsBackend;
}

namespace hg::engine::physics {
	/**
	 * One simulated world; create it through `PhysicsBackend::makeWorld` and drop it before the backend is destroyed.
	 *
	 * Creation, destruction and transform access belong to the creation context, `step` to the stepping context;
	 * they must not overlap. `step` may resume on another worker between fiber suspensions, the state has no thread affinity.
	 */
	class PhysicsWorld {
	public:
		struct State;

	public:
		PhysicsWorld(ref<PhysicsBackend> backend_, ref<const PhysicsWorldDesc> desc_);

		PhysicsWorld(mref<PhysicsWorld>) = delete;

		PhysicsWorld(cref<PhysicsWorld>) = delete;

		~PhysicsWorld();

	private:
		UniquePtr<State> _state;

	public:
		/** Panics when `limits.maxBodies` bodies are alive. */
		[[nodiscard]] BodyHandle createBody(ref<const BodyDesc> desc_);

		void destroyBody(BodyHandle body_);

		void setTransform(
			BodyHandle body_,
			ref<const math::WorldPosition> position_,
			ref<const math::fquaternion> rotation_,
			bool activate_
		);

		/** Panics when the backend is stopped or a body pair / contact limit overflows; `collisionSteps_` must be positive. */
		void step(float deltaSeconds_, u32 collisionSteps_);

	public:
		[[nodiscard]] ref<const math::WorldPosition> origin() const noexcept;

		[[nodiscard]] std::pair<math::WorldPosition, math::fquaternion> transform(BodyHandle body_) const;

		[[nodiscard]] bool alive(BodyHandle body_) const noexcept;
	};
}
