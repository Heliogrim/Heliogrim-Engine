#pragma once

#include "Light.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics {
	/** `direction_` is the way the light travels. */
	[[nodiscard]] GlslLight makeDirectionalLight(ref<const math::fvec3> luminance_, ref<const math::fvec3> direction_);

	[[nodiscard]] GlslLight makePointLight(ref<const math::fvec3> luminance_, ref<const math::fvec3> position_, const f32 limit_);

	/**
	 * @param innerCone_ Angle in degrees between the axis and the end of the full brightness; at most `outerCone_`.
	 * @param outerCone_ Angle in degrees between the axis and the edge of the cone.
	 */
	[[nodiscard]] GlslLight makeSpotLight(
		ref<const math::fvec3> luminance_,
		ref<const math::fvec3> position_,
		ref<const math::fvec3> direction_,
		const f32 limit_,
		const f32 innerCone_,
		const f32 outerCone_
	);
}
