#pragma once

#include "BodyHandle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	/**
	 * Closest hit of a ray; `normal` is unit length, in world space, on the hit surface facing the caster.
	 */
	struct RayHit {
		BodyHandle body;
		math::WorldPosition point;
		math::fvec3 normal;
		f32 fraction;
	};

	/**
	 * Closest hit of a shape cast; `point` lies on the hit body, `normal` is unit length, in world space,
 * pointing from the hit body toward the caster.
	 */
	struct ShapeCastHit {
		BodyHandle body;
		math::WorldPosition point;
		math::fvec3 normal;
		f32 fraction;
	};
}
