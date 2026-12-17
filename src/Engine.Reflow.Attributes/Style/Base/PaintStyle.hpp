#pragma once

#include "../StyleAttribute.hpp"
#include "../StyleAttributes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
#endif

namespace hg::engine::reflow {
	namespace attr {
		struct PaintStyle {
			constexpr static inline auto tint = "tint"sv;
			constexpr static inline auto borderRadius = "borderRadius"sv;
			inline constexpr static auto borderColor = "borderColor"sv;
			inline constexpr static auto borderWidth = "borderWidth"sv;
		};
	}

	struct PaintStyleAttributes final :
		StyleAttributes<
			NamedAttribute<attr::PaintStyle::tint, StyleAttribute<color>>,
			NamedAttribute<attr::PaintStyle::borderRadius, StyleAttribute<math::fvec4>>,
				NamedAttribute<attr::PaintStyle::borderColor, StyleAttribute<color>>,
				NamedAttribute<attr::PaintStyle::borderWidth, StyleAttribute<f32>>
		> {
		using StyleAttributes::StyleAttributes;
	};
}
