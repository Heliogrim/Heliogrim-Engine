#pragma once

#include "PhysicsSceneSystem.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
#endif

namespace hg::engine::physics {
	/**
	 * Forwards spatial queries to the world of one scene; read-only outside PhysicsTick,
 * overlap order is backend broad-phase order and not deterministic.
	 */
	class PhysicsQueryService final {
	public:
		using this_type = PhysicsQueryService;

	public:
		explicit PhysicsQueryService(ref<PhysicsSceneSystem> scene_) noexcept;

	private:
		ptr<PhysicsSceneSystem> _scene;

	public:
		[[nodiscard]] Opt<RayHit> rayCast(ref<const math::WorldPosition> from_, ref<const math::fvec3> delta_) const;

		[[nodiscard]] Opt<ShapeCastHit> shapeCast(
			const ShapeHandle shape_,
			ref<const math::WorldPosition> from_,
			ref<const math::fquaternion> rotation_,
			ref<const math::fvec3> delta_
		) const;

		void overlap(
			const ShapeHandle shape_,
			ref<const math::WorldPosition> position_,
			ref<const math::fquaternion> rotation_,
			ref<Vector<BodyHandle>> out_
		) const;
	};
}
