#pragma once

#include "../PropertyTarget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui::service {
	/* Azimuth and elevation of the sun in degrees, the opposite of the ray of the light. */
	[[nodiscard]] extern math::dvec2 lightAnglesOf(ref<const math::Rotator> rotator_);

	/* The turn of the light around its own axis is not kept. */
	[[nodiscard]] extern math::Rotator lightRotatorOf(ref<const math::dvec2> angles_);

	extern void bindLightDirection(
		ref<engine::reflow::uikit::DirectionField> field_,
		ref<const sptr<PropertyTarget>> target_
	);
}
