#pragma once

#include "DirectionPoint.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

// Angles are { azimuth, elevation } in degrees; azimuth 0 is north and 90 east
namespace hg::engine::reflow::uikit {
	/** Unit vector to the sun; x east, y up, z north. */
	[[nodiscard]] extern math::dvec3 directionOf(ref<const math::dvec2> angles_);

	/** Of a unit vector; the azimuth is 0 straight up and down. */
	[[nodiscard]] extern math::dvec2 anglesOf(ref<const math::dvec3> direction_);

	/** Into 0 up to, not including, 360. */
	[[nodiscard]] extern f64 wrappedAzimuth(const f64 degrees_);

	/** Whether both point the same way, at a pole with any azimuth. */
	[[nodiscard]] extern bool sameDirection(ref<const math::dvec2> left_, ref<const math::dvec2> right_);

	[[nodiscard]] extern DirectionPoint directionPointOf(ref<const math::dvec2> angles_);
}
