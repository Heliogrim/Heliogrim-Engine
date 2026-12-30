#include "LightRecord.hpp"

import Engine.Common;
import std;

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	[[nodiscard]] f32 cosDegrees(const f32 degrees_);
}

GlslLight hg::engine::graphics::makeDirectionalLight(ref<const math::fvec3> luminance_, ref<const math::fvec3> direction_) {
	return GlslLight {
		.luminance = math::fvec4 { luminance_, 0.F },
		.position = math::fvec4 { math::vec3_zero, 0.F },
		.direction = math::fvec4 { direction_, 0.F },
		.limit = 0.F,
		.type = LightType::eDirectional,
		.cosInner = 0.F,
		.cosOuter = 0.F
	};
}

GlslLight hg::engine::graphics::makePointLight(
	ref<const math::fvec3> luminance_,
	ref<const math::fvec3> position_,
	const f32 limit_
) {
	return GlslLight {
		.luminance = math::fvec4 { luminance_, 0.F },
		.position = math::fvec4 { position_, 0.F },
		.direction = math::fvec4 { math::vec3_zero, 0.F },
		.limit = limit_,
		.type = LightType::ePoint,
		.cosInner = 0.F,
		.cosOuter = 0.F
	};
}

GlslLight hg::engine::graphics::makeSpotLight(
	ref<const math::fvec3> luminance_,
	ref<const math::fvec3> position_,
	ref<const math::fvec3> direction_,
	const f32 limit_,
	const f32 innerCone_,
	const f32 outerCone_
) {
	return GlslLight {
		.luminance = math::fvec4 { luminance_, 0.F },
		.position = math::fvec4 { position_, 0.F },
		.direction = math::fvec4 { direction_, 0.F },
		.limit = limit_,
		.type = LightType::eSpot,
		.cosInner = cosDegrees(std::min(innerCone_, outerCone_)),
		.cosOuter = cosDegrees(outerCone_)
	};
}

/**/

namespace {
	f32 cosDegrees(const f32 degrees_) {
		return std::cos(std::clamp(degrees_, 0.F, 180.F) * math::pi_f / 180.F);
	}
}
