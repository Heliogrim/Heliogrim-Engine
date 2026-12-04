#pragma once

#include "Shadow.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/**
	 * The cascade view-projections and split depths of a directional light for the camera `view_` / `projection_`.
	 * Shared by the shadow pass and the scene view so both compute the same cascades.
	 */
	[[nodiscard]] GlslDirectionalShadow computeDirectionalCascades(
		ref<const math::mat4> view_,
		ref<const math::mat4> projection_,
		ref<const math::fvec3> lightDirection_
	);
}
