#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::reflow::uikit {
	/* The opaque engine color of a math color in sRGB. */
	[[nodiscard]] inline engine::color opaqueColor(ref<const math::dvec3> srgb_) noexcept {
		const auto bytes = math::colorBytes(srgb_);
		return engine::color {
			static_cast<f32>(bytes[0]),
			static_cast<f32>(bytes[1]),
			static_cast<f32>(bytes[2]),
			255.F
		};
	}
}
