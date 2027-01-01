#pragma once

#include <Engine.Reflow/ReflowPlacement.hpp>
#include <Engine.Reflow/ReflowWrap.hpp>
#include <Engine.Reflow/TextAlign.hpp>

#include "../StyleAttribute.hpp"
#include "../StyleAttributes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Type;
import Engine.Graphics;
#endif

namespace hg::engine::reflow {
	namespace attr {
		struct TextStyle {
			constexpr static inline auto font = "font"sv;
			constexpr static inline auto fontSize = "fontSize"sv;
			constexpr static inline auto lineHeight = "lineHeight"sv;

			constexpr static inline auto textAlign = "textAlign"sv;
			constexpr static inline auto textEllipse = "textEllipse"sv;
			constexpr static inline auto textWrap = "textWrap"sv;

			constexpr static inline auto color = "color"sv;

			/* Alpha 0 means not drawn */
			inline constexpr static auto caretColor = "caretColor"sv;
			inline constexpr static auto selectionColor = "selectionColor"sv;
			inline constexpr static auto highlightColor = "highlightColor"sv;
		};

		struct TextEllipse {
			inline constexpr static u32 off = 0uL;
			inline constexpr static u32 end = 1uL;
			inline constexpr static u32 front = 2uL;
		};
	}

	struct TextStyleAttributes final :
		public StyleAttributes<
			NamedAttribute<attr::TextStyle::font, StyleAttribute<TypedAssetGuid<engine::assets::FontAsset>, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::fontSize, StyleAttribute<float, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::lineHeight, StyleAttribute<float, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::textAlign, StyleAttribute<TextAlign, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::textEllipse, StyleAttribute<u32, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::textWrap, StyleAttribute<ReflowWrap, ReflowPhase::eLayout>>,
			NamedAttribute<attr::TextStyle::color, StyleAttribute<color>>,
			NamedAttribute<attr::TextStyle::caretColor, StyleAttribute<color>>,
			NamedAttribute<attr::TextStyle::selectionColor, StyleAttribute<color>>,
			NamedAttribute<attr::TextStyle::highlightColor, StyleAttribute<color>>
		> {
		using StyleAttributes::StyleAttributes;
	};
}
