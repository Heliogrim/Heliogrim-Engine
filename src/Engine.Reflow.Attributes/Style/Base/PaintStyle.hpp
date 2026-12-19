#pragma once

#include "../StyleAttribute.hpp"
#include "../StyleAttributes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Graphics;
#endif

namespace hg::engine::reflow {
	namespace attr {
		struct PaintStyle {
			inline constexpr static auto tint = "tint"sv;
			inline constexpr static auto borderRadius = "borderRadius"sv;
			inline constexpr static auto borderColor = "borderColor"sv;
			inline constexpr static auto borderWidth = "borderWidth"sv;
			inline constexpr static auto ringColor = "ringColor"sv;
			inline constexpr static auto ringWidth = "ringWidth"sv;
			inline constexpr static auto barColor = "barColor"sv;
			inline constexpr static auto barWidth = "barWidth"sv;
		};
	}

	struct PaintStyleAttributes final :
		StyleAttributes<
			NamedAttribute<attr::PaintStyle::tint, StyleAttribute<color>>,
			NamedAttribute<attr::PaintStyle::borderRadius, StyleAttribute<math::fvec4>>,
			NamedAttribute<attr::PaintStyle::borderColor, StyleAttribute<color>>,
			NamedAttribute<attr::PaintStyle::borderWidth, StyleAttribute<f32>>,
			NamedAttribute<attr::PaintStyle::ringColor, StyleAttribute<color>>,
			NamedAttribute<attr::PaintStyle::ringWidth, StyleAttribute<f32>>,
			NamedAttribute<attr::PaintStyle::barColor, StyleAttribute<color>>,
			NamedAttribute<attr::PaintStyle::barWidth, StyleAttribute<f32>>
		> {
		using StyleAttributes::StyleAttributes;
	};
}
