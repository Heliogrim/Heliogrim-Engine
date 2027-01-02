#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	/* A direction of a light as its field showed it: the light stores neither the azimuth of a pole nor rounding. */
	struct LightAngles {
		engine::acs::ComponentKey key;
		math::Rotator rotator;
		math::dvec2 angles;
	};
}
