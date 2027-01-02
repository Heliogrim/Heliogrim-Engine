#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::editor::ui {
	[[nodiscard]] constexpr engine::color hex(const u32 rgb_, const f32 alpha_ = 1.F) noexcept {
		return engine::color {
			static_cast<f32>((rgb_ >> 16uL) & 0xFFuL),
			static_cast<f32>((rgb_ >> 8uL) & 0xFFuL),
			static_cast<f32>(rgb_ & 0xFFuL),
			alpha_ * 255.F
		};
	}

	[[nodiscard]] constexpr engine::color withAlpha(const engine::color color_, const f32 alpha_) noexcept {
		return engine::color { color_.x, color_.y, color_.z, alpha_ * 255.F };
	}

	inline constexpr f32 disabledOpacity = 0.4F;

	[[nodiscard]] constexpr engine::color dimmed(const engine::color color_) noexcept {
		return engine::color { color_.x, color_.y, color_.z, color_.w * disabledOpacity };
	}

	// color_ painted over an opaque base_, so nothing below shows through
	[[nodiscard]] constexpr engine::color blended(const engine::color color_, const engine::color base_) noexcept {
		const auto alpha = color_.w / 255.F;
		return engine::color {
			base_.x + (color_.x - base_.x) * alpha,
			base_.y + (color_.y - base_.y) * alpha,
			base_.z + (color_.z - base_.z) * alpha,
			255.F
		};
	}

	struct CoalRamp {
		engine::color n0, n1, n2, n3, n4, n5, n6, n7, n8, n9, n10, n11, n12;
	};

	struct AccentRamp {
		engine::color v900, v800, v700, v600, v500, v400, v300, v200;
	};

	struct SemanticColors {
		engine::color success, warning, danger, info, dangerText;
	};

	struct AxisColors {
		engine::color x, y, z;
	};

	struct RadiusTokens {
		f32 checkbox = 4.F;
		f32 lampGlyph = 2.F;
		f32 mixedGlyph = 1.F;
		f32 tickGlyph = 1.F;
		f32 toggleTrack = 8.F;
		f32 toggleKnob = 6.F;
		f32 sliderBar = 2.F;
		f32 sliderHandle = 6.F;
		f32 colorArea = 6.F;
		f32 colorAreaHandle = 6.F;
		f32 colorBar = 6.F;
		f32 colorBarHandle = 3.F;
		f32 colorSwatch = 4.F;
		f32 cascadeAxis = 3.F;
		f32 cascadeBorder = 1.F;
		f32 tabSlot = 4.F;
		f32 kbd = 4.F;
		f32 badge = 4.F;
		f32 notice = 6.F;
		f32 lockBar = 6.F;
		f32 tooltip = 6.F;
		f32 field = 6.F;
		f32 menuItem = 6.F;
		f32 segment = 7.F;
		f32 segmentItem = 5.F;
		f32 popup = 10.F;
		f32 island = 10.F;
		f32 chip = 11.F;
		f32 modal = 12.F;
	};

	struct TypeTokens {
		f32 badge = 10.F;
		f32 caps = 10.5F;
		f32 chip = 11.F;
		f32 small = 11.5F;
		f32 secondary = 12.F;
		f32 base = 13.F;
		f32 title = 15.F;
	};

	struct SizeTokens {
		f32 border = 1.F;
		f32 rowGap = 4.F;
		f32 islandGap = 8.F;
		f32 menuRow = 26.F;
		f32 menuRowPadX = 8.F;
		f32 menuRowGap = 9.F;
		f32 menuIcon = 14.F;
		f32 menuHeadingPadTop = 4.F;
		f32 menuHeadingPadBottom = 2.F;
		f32 menuSeparatorPadX = 6.F;
		f32 menuSeparatorPadY = 3.F;
		f32 footer = 26.F;
		f32 control = 28.F;
		f32 controlSmall = 24.F;
		f32 buttonPad = 12.F;
		f32 buttonPadSmall = 9.F;
		f32 buttonIconGap = 6.F;
		f32 listRow = 28.F;
		f32 islandHeader = 34.F;
		f32 header = 38.F;
		f32 windowButton = 46.F;
		f32 windowGlyph = 10.F;
		f32 toastWidth = 340.F;
		f32 tabSlot = 14.F;
		f32 tabBandPadStart = 12.F;
		f32 tabBandPadEnd = 10.F;
		f32 tabGap = 4.F;
		f32 tabPadX = 11.F;
		f32 tabPadY = 5.F;
		f32 tabContentGap = 6.F;
		f32 tabDot = 6.F;
		f32 icon = 16.F;
		f32 iconButton = 26.F;
		f32 iconButtonGlyph = 14.F;
		f32 ctrlkWidth = 360.F;
		f32 ctrlkHeight = 26.F;
		f32 chipHeight = 22.F;
		f32 chipPadX = 8.F;
		f32 chipGap = 5.F;
		/* The "+N" chip is as wide for every count, up to three digits. */
		f32 chipMoreWidth = 54.F;
		f32 kbdPadX = 5.F;
		f32 kbdPadY = 1.F;
		f32 badgePadX = 6.F;
		f32 badgePadY = 1.F;
		f32 dot = 6.F;
		f32 tooltipPadX = 8.F;
		f32 tooltipPadY = 4.F;
		f32 tooltipKbdGap = 6.F;
		f32 noticePadX = 9.F;
		f32 noticePadY = 6.F;
		f32 noticeIconGap = 7.F;
		f32 toastIcon = 16.F;
		f32 segmentPad = 2.F;
		f32 segmentGap = 2.F;
		f32 dropdownPad = 4.F;
		f32 dropdownTextPadX = 8.F;
		f32 unitFieldWidth = 78.F;
		f32 checkbox = 14.F;
		f32 checkboxGap = 7.F;
		f32 checkboxRing = 1.5F;
		// Whole pixels around the box, so the box itself stays pixel-aligned under the 1.5 px ring.
		f32 checkboxRingSpace = 2.F;
		f32 lampGlyph = 8.F;
		f32 mixedGlyphWidth = 10.F;
		f32 mixedGlyphHeight = 2.F;
		f32 tickGlyph = 10.F;
		f32 toggleWidth = 30.F;
		f32 toggleHeight = 16.F;
		f32 toggleKnob = 12.F;
		f32 togglePad = 2.F;
		f32 toggleHalo = 3.F;
		f32 sliderBar = 4.F;
		f32 sliderHandle = 12.F;
		f32 sliderHandleRing = 3.F;
		f32 colorAreaHeight = 140.F;
		f32 colorAreaHandle = 12.F;
		f32 colorAreaHandleBorder = 2.F;
		f32 colorBarHeight = 12.F;
		f32 colorBarHandleWidth = 8.F;
		f32 colorBarHandleHeight = 16.F;
		// The dark ring which keeps a colour handle visible on any colour
		f32 colorHandleDarkRing = 1.F;
		f32 colorHandleDarkRingHover = 2.F;
		f32 colorSwatchWidth = 22.F;
		f32 colorSwatchHeight = 20.F;
		// One half, the pair of before and now is two of them
		f32 colorPairHalfWidth = 20.F;
		f32 colorPairHeight = 28.F;
		// The colour picker: its outer width, the padding inside its border and the gaps between visible edges
		f32 colorPickerWidth = 250.F;
		f32 colorPickerPadding = 12.F;
		f32 colorPickerGap = 10.F;
		f32 colorPickerTightGap = 6.F;
		f32 colorPickerFieldGap = 8.F;
		f32 colorPickerRecentGap = 5.F;
		f32 colorPickerKelvinWidth = 70.F;
		// Fixed, so H, S, V get equal parts and the sliders of R, G, B start in one line
		f32 colorPickerLetterWidth = 9.F;
		// The cascade split: its track, the axis and the ranges in it, and the line of a border
		f32 cascadeTrack = 30.F;
		f32 cascadeAxis = 14.F;
		f32 cascadeSegment = 12.F;
		f32 cascadeBorderWidth = 2.F;
		f32 cascadeBorderHeight = 20.F;
		// The globe of a direction: its box, the face in it which leaves room for the focus ring, and what is on it
		f32 globe = 64.F;
		f32 globeFace = 56.F;
		f32 globeDot = 8.F;
		f32 globeNeedle = 2.F;
		f32 globeLine = 1.F;
		f32 globeLabelText = 7.F;
		f32 globeGap = 10.F;
		// The border box of the number beside a slider, and what lies between the two
		f32 sliderNumberWidth = 64.F;
		// Narrower, two of them share a row with their slider
		f32 rangeNumberWidth = 54.F;
		f32 sliderGap = 8.F;
		// Whole pixels around the well, so the host reserves the focus ring the row would clip.
		f32 fieldRingSpace = 3.F;
		f32 sectionMargin = 6.F;
		f32 sectionMarginTop = 4.F;
		f32 sectionPadY = 7.F;
		f32 sectionPadLeft = 6.F;
		f32 sectionPadRight = 12.F;
		f32 sectionGapBelow = 12.F;
		f32 foldGap = 6.F;
		f32 foldHeadGap = 4.F;
		f32 foldChevron = 12.F;
		// The closed arrow sits this much low in the font
		f32 foldArrowClosedLift = 1.F;
		f32 treePopupWidth = 260.F;
		f32 treePopupHeight = 320.F;
		f32 treePopupPad = 8.F;
		f32 treePopupGap = 6.F;
		f32 treeRowPadX = 8.F;
		f32 headButtonGap = 2.F;
		f32 headGap = 8.F;
		f32 headPadRight = 10.F;
		f32 headPadX = 12.F;
		f32 headPadBottom = 9.F;
		f32 chipRowPadBottom = 8.F;
		f32 searchPadBottom = 6.F;
		f32 lockGap = 6.F;
		f32 lockIcon = 12.F;
		f32 lockMarginBottom = 8.F;
		f32 lockMarginX = 12.F;
		f32 lockPadX = 8.F;
		f32 lockPadY = 5.F;
		f32 advancedMarginTop = 6.F;
		f32 advancedMarginX = 12.F;
		f32 advancedPadX = 8.F;
		f32 advancedPadY = 4.F;
		// Outer height of a field; rows which force a height use this, or the well collapses.
		f32 fieldHostHeight = control + 2.F * fieldRingSpace;
		f32 fieldPadX = 8.F;
		f32 fieldGap = 6.F;
		f32 searchIcon = 14.F;
		f32 fieldChangedDot = 5.F;
		f32 fieldLabelGap = 5.F;
		f32 fieldResetPadX = 3.F;
		f32 fieldRowLabelWidth = 118.F;
		f32 fieldRowGap = 8.F;
		f32 fieldRowPadX = 12.F;
		f32 fieldRowMessageGap = 6.F;
		// A descender reaches below the line box, which the row around a text clips
		f32 fieldTextDescent = 2.F;
		f32 vectorTabWidth = 16.F;
		f32 vectorLinkSize = control;
	};

	/** Alpha of the tinted button fills, borders and states over the surface below. */
	struct TintTokens {
		f32 primaryFill = 0.13F;
		f32 primaryBorder = 0.45F;
		f32 primaryHover = 0.20F;
		f32 primaryPress = 0.20F;
		f32 dangerFill = 0.08F;
		f32 dangerBorder = 0.35F;
		f32 dangerHover = 0.14F;
		f32 dangerPress = 0.10F;
		f32 noticeWarnFill = 0.09F;
		f32 noticeWarnBorder = 0.28F;
		f32 noticeBadFill = 0.08F;
		f32 noticeBadBorder = 0.30F;
		f32 noticeInfoFill = 0.07F;
		f32 noticeInfoBorder = 0.25F;
		f32 cascadeFar = 0.7F;
		f32 segmentRing = 0.18F;
		f32 toggleRing = 0.18F;
	};

	/** Colors of Windows 11 for the close button of the window, not part of the brand palette. */
	struct WindowCloseColors {
		engine::color hover = hex(0xc42b1c);
		engine::color press = hex(0xc42b1c, 0.90F);
	};

	/** Fill and text of the tinted badges; the neutral badge and the info text use the coal and frost ramps. */
	struct BadgeColors {
		engine::color badFill = hex(0x3d1618);
		engine::color badText = hex(0xf7a3a6);
		engine::color warnFill = hex(0x3a3112);
		engine::color warnText = hex(0xf5dc8e);
		engine::color okFill = hex(0x16392a);
		engine::color okText = hex(0x8fe0b6);
		engine::color infoFill = hex(0x0d3a57);
	};

	/** Lines which lie on any colour, so no ramp fits them. */
	struct EdgeColors {
		engine::color swatch = hex(0xffffff, 0.15F);
		engine::color handle = hex(0x000000, 0.53F);
	};

	struct EditorTokens {
		CoalRamp coal;
		AccentRamp ember;
		AccentRamp frost;
		SemanticColors semantic;
		AxisColors axis;
		RadiusTokens radius;
		TypeTokens type;
		SizeTokens size;
		TintTokens tint;
		BadgeColors badge;
		WindowCloseColors windowClose;
		EdgeColors edge;
	};

	inline constexpr EditorTokens editorTokens {
		.coal = {
			hex(0x060607), hex(0x0b0b0d), hex(0x111113), hex(0x151518), hex(0x1b1b1f), hex(0x232328), hex(0x2e2e34),
			hex(0x3d3d44), hex(0x55555d), hex(0x75757e), hex(0x9a9aa2), hex(0xc4c4ca), hex(0xececee)
		},
		.ember = {
			hex(0x2a0e05), hex(0x4d1907), hex(0x7a2609), hex(0xb5390d), hex(0xff6a1f), hex(0xff8a4a), hex(0xffab7a),
			hex(0xffd3b8)
		},
		.frost = {
			hex(0x06202f), hex(0x0b3550), hex(0x115079), hex(0x1f7cb5), hex(0x5cc8ff), hex(0x86d7ff), hex(0xb3e7ff),
			hex(0xdaf3ff)
		},
		.semantic = { hex(0x3fbf7f), hex(0xf2c94c), hex(0xf0555a), hex(0x5cc8ff), hex(0xf7a3a6) },
		.axis = { hex(0xf0564f), hex(0x7cc24f), hex(0x4a8ff0) },
		.radius = {},
		.type = {},
		.size = {},
		.tint = {},
		.badge = {},
		.edge = {}
	};
}
