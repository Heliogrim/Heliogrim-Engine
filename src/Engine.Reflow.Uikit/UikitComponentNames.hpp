#pragma once

#include "Atom/Label/Tone.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	enum class ButtonVariant : u8 {
		eSecondary,
		ePrimary,
		eDestructive,
		eGhost
	};

	enum class ButtonSize : u8 {
		eDefault,
		eSmall
	};

	struct ButtonKeys {
		StringView surface;
		StringView text;
		StringView pad;
	};

	struct LabelKeys {
		StringView surface;
		StringView text;
	};

	/**
	 * Component style keys the uikit widgets set on their surfaces; a theme styles them by these names.
	 */
	struct UikitComponentNames {
		constexpr static auto button = "button"sv;
		constexpr static auto buttonText = "button-text"sv;
		constexpr static auto buttonPad = "button-pad"sv;
		constexpr static auto buttonPadSmall = "button-pad-small"sv;
		constexpr static auto buttonIconGap = "button-icon-gap"sv;
		constexpr static auto buttonSmall = "button-small"sv;
		constexpr static auto buttonTextSmall = "button-text-small"sv;
		constexpr static auto primaryButton = "primary-button"sv;
		constexpr static auto primaryButtonText = "primary-button-text"sv;
		constexpr static auto primaryButtonSmall = "primary-button-small"sv;
		constexpr static auto primaryButtonTextSmall = "primary-button-text-small"sv;
		constexpr static auto destructiveButton = "destructive-button"sv;
		constexpr static auto destructiveButtonText = "destructive-button-text"sv;
		constexpr static auto destructiveButtonSmall = "destructive-button-small"sv;
		constexpr static auto destructiveButtonTextSmall = "destructive-button-text-small"sv;
		constexpr static auto ghostButton = "ghost-button"sv;
		constexpr static auto ghostButtonText = "ghost-button-text"sv;
		constexpr static auto ghostButtonSmall = "ghost-button-small"sv;
		constexpr static auto ghostButtonTextSmall = "ghost-button-text-small"sv;

		constexpr static auto kbd = "kbd"sv;
		constexpr static auto kbdText = "kbd-text"sv;
		constexpr static auto chip = "chip"sv;
		constexpr static auto chipText = "chip-text"sv;
		constexpr static auto badge = "badge"sv;
		constexpr static auto badgeText = "badge-text"sv;
		constexpr static auto badgeBad = "badge-bad"sv;
		constexpr static auto badgeBadText = "badge-bad-text"sv;
		constexpr static auto badgeWarn = "badge-warn"sv;
		constexpr static auto badgeWarnText = "badge-warn-text"sv;
		constexpr static auto badgeOk = "badge-ok"sv;
		constexpr static auto badgeOkText = "badge-ok-text"sv;
		constexpr static auto badgeInfo = "badge-info"sv;
		constexpr static auto badgeInfoText = "badge-info-text"sv;
		constexpr static auto dot = "dot"sv;
		constexpr static auto dotOk = "dot-ok"sv;
		constexpr static auto dotWarn = "dot-warn"sv;
		constexpr static auto dotBad = "dot-bad"sv;
		constexpr static auto dotInfo = "dot-info"sv;
		constexpr static auto noticeWarn = "notice-warn"sv;
		constexpr static auto noticeWarnText = "notice-warn-text"sv;
		constexpr static auto noticeBad = "notice-bad"sv;
		constexpr static auto noticeBadText = "notice-bad-text"sv;
		constexpr static auto noticeInfo = "notice-info"sv;
		constexpr static auto noticeInfoText = "notice-info-text"sv;
		constexpr static auto noticeGrey = "notice-grey"sv;
		constexpr static auto noticeGreyText = "notice-grey-text"sv;
		constexpr static auto noticeIconGap = "notice-icon-gap"sv;
		constexpr static auto noticePadX = "notice-pad-x"sv;
		constexpr static auto noticePadY = "notice-pad-y"sv;
		constexpr static auto segment = "segment"sv;
		constexpr static auto segmentItem = "segment-item"sv;
		constexpr static auto segmentText = "segment-text"sv;
		constexpr static auto segmentPad = "segment-pad"sv;
		constexpr static auto segmentGap = "segment-gap"sv;
		constexpr static auto checkboxBox = "checkbox-box"sv;
		constexpr static auto checkboxLamp = "checkbox-lamp"sv;
		constexpr static auto checkboxTick = "checkbox-tick"sv;
		constexpr static auto checkboxText = "checkbox-text"sv;
		constexpr static auto checkboxGap = "checkbox-gap"sv;
		constexpr static auto checkboxGlyphOff = "checkbox-glyph-off"sv;
		constexpr static auto checkboxLampOn = "checkbox-lamp-on"sv;
		constexpr static auto checkboxMixed = "checkbox-mixed"sv;
		constexpr static auto checkboxTickOn = "checkbox-tick-on"sv;
		constexpr static auto toggleHost = "toggle-host"sv;
		constexpr static auto toggleTrack = "toggle-track"sv;
		constexpr static auto toggleKnob = "toggle-knob"sv;
		constexpr static auto togglePad = "toggle-pad"sv;
		constexpr static auto tooltip = "tooltip"sv;
		constexpr static auto tooltipText = "tooltip-text"sv;
		constexpr static auto tooltipPadX = "tooltip-pad-x"sv;
		constexpr static auto tooltipPadY = "tooltip-pad-y"sv;
		constexpr static auto tooltipKbdGap = "tooltip-kbd-gap"sv;

		constexpr static auto tab = "tab"sv;
		constexpr static auto tabStack = "tab-stack"sv;
		constexpr static auto tabTitle = "tab-title"sv;
		constexpr static auto tabSlot = "tab-slot"sv;
		constexpr static auto tabDirty = "tab-dirty"sv;
		constexpr static auto tabClose = "tab-close"sv;
		constexpr static auto tabBandPadStart = "tab-band-pad-start"sv;
		constexpr static auto tabBandPadEnd = "tab-band-pad-end"sv;
		constexpr static auto tabGap = "tab-gap"sv;
		constexpr static auto tabPadX = "tab-pad-x"sv;
		constexpr static auto tabPadY = "tab-pad-y"sv;
		constexpr static auto tabContentGap = "tab-content-gap"sv;
		constexpr static auto island = "island"sv;
		constexpr static auto islandDivider = "island-divider"sv;
		constexpr static auto islandAction = "island-action"sv;
		constexpr static auto splitHandle = "split-handle"sv;
		constexpr static auto edgeStrip = "edge-strip"sv;
		constexpr static auto treeRow = "tree-row"sv;

		constexpr static auto field = "field"sv;
		constexpr static auto fieldText = "field-text"sv;
		constexpr static auto fieldHost = "field-host"sv;
		constexpr static auto fieldPad = "field-pad"sv;
		constexpr static auto fieldGap = "field-gap"sv;
		constexpr static auto fieldUnitText = "field-unit-text"sv;
		constexpr static auto dropdownCaret = "dropdown-caret"sv;
		constexpr static auto dropdownList = "dropdown-list"sv;
		constexpr static auto dropdownPad = "dropdown-pad"sv;
		constexpr static auto dropdownRow = "dropdown-row"sv;
		constexpr static auto dropdownText = "dropdown-text"sv;
		constexpr static auto unitFieldUnit = "unit-field-unit"sv;
		constexpr static auto unitFieldPart = "unit-field-part"sv;
		constexpr static auto unitFieldWell = "unit-field-well"sv;
		constexpr static auto unitFieldLine = "unit-field-line"sv;
		constexpr static auto unitFieldFillHost = "unit-field-fill-host"sv;
		constexpr static auto unitFieldFill = "unit-field-fill"sv;
		constexpr static auto fieldMonoText = "field-mono-text"sv;
		constexpr static auto fieldMixedText = "field-mixed-text"sv;
		constexpr static auto fieldLabelText = "field-label-text"sv;
		constexpr static auto fieldChangedDot = "field-changed-dot"sv;
		constexpr static auto fieldLabelGap = "field-label-gap"sv;
		constexpr static auto fieldReset = "field-reset"sv;
		constexpr static auto fieldResetText = "field-reset-text"sv;
		constexpr static auto fieldRowLabel = "field-row-label"sv;
		constexpr static auto fieldRowGap = "field-row-gap"sv;
		constexpr static auto fieldRowPad = "field-row-pad"sv;
		constexpr static auto fieldRowMessage = "field-row-message"sv;
		constexpr static auto fieldRowMessageIndent = "field-row-message-indent"sv;
		constexpr static auto fieldRowControl = "field-row-control"sv;
		constexpr static auto codeLinkLine = "code-link-line"sv;
		constexpr static auto codeLinkIcon = "code-link-icon"sv;
		constexpr static auto searchIcon = "search-icon"sv;
		constexpr static auto searchTrailing = "search-trailing"sv;
		constexpr static auto vectorTab = "vector-tab"sv;
		constexpr static auto vectorTabX = "vector-tab-x"sv;
		constexpr static auto vectorTabY = "vector-tab-y"sv;
		constexpr static auto vectorTabZ = "vector-tab-z"sv;
		constexpr static auto vectorTabText = "vector-tab-text"sv;
		constexpr static auto vectorLink = "vector-link"sv;
		constexpr static auto vectorLinkIcon = "vector-link-icon"sv;

		constexpr static auto sliderTrack = "slider-track"sv;
		constexpr static auto sliderBar = "slider-bar"sv;
		constexpr static auto sliderFill = "slider-fill"sv;
		constexpr static auto sliderHandle = "slider-handle"sv;
		constexpr static auto sliderHandleMixed = "slider-handle-mixed"sv;
		constexpr static auto sliderGap = "slider-gap"sv;
		constexpr static auto sliderNumber = "slider-number"sv;
		constexpr static auto rangeNumber = "range-number"sv;

		constexpr static auto colorArea = "color-area"sv;
		constexpr static auto colorAreaHue = "color-area-hue"sv;
		constexpr static auto colorAreaShade = "color-area-shade"sv;
		constexpr static auto colorAreaHandle = "color-area-handle"sv;

		constexpr static auto colorBarTrack = "color-bar-track"sv;
		constexpr static auto colorBar = "color-bar"sv;
		constexpr static auto colorBarHandle = "color-bar-handle"sv;

		constexpr static auto colorSwatch = "color-swatch"sv;
		constexpr static auto colorSwatchRecent = "color-swatch-recent"sv;
		constexpr static auto colorSwatchEmpty = "color-swatch-empty"sv;

		constexpr static auto colorPicker = "color-picker"sv;
		constexpr static auto colorPickerPage = "color-picker-page"sv;
		constexpr static auto colorPickerCaption = "color-picker-caption"sv;
		constexpr static auto colorPickerLabel = "color-picker-label"sv;
		constexpr static auto colorPickerEyedropper = "color-picker-eyedropper"sv;
		constexpr static auto colorSwatchPair = "color-swatch-pair"sv;
		constexpr static auto colorSwatchBefore = "color-swatch-before"sv;
		constexpr static auto colorSwatchNow = "color-swatch-now"sv;
		constexpr static auto colorPickerTabs = "color-picker-tabs"sv;
		constexpr static auto colorPickerInset = "color-picker-inset"sv;
		constexpr static auto colorPickerRingInset = "color-picker-ring-inset"sv;
		constexpr static auto colorPickerNumbersInset = "color-picker-numbers-inset"sv;
		constexpr static auto colorPickerKelvin = "color-picker-kelvin"sv;
		constexpr static auto colorPickerGapTabs = "color-picker-gap-tabs"sv;
		constexpr static auto colorPickerGapRows = "color-picker-gap-rows"sv;
		constexpr static auto colorPickerGapBar = "color-picker-gap-bar"sv;
		constexpr static auto colorPickerGapCaption = "color-picker-gap-caption"sv;
		constexpr static auto colorPickerGapNumbers = "color-picker-gap-numbers"sv;
		constexpr static auto colorPickerGapSliders = "color-picker-gap-sliders"sv;
		constexpr static auto colorPickerGapSwatches = "color-picker-gap-swatches"sv;
		constexpr static auto colorPickerGapRecent = "color-picker-gap-recent"sv;
		constexpr static auto colorPickerGapRecents = "color-picker-gap-recents"sv;
		constexpr static auto colorPickerGapBottom = "color-picker-gap-bottom"sv;
		constexpr static auto colorPickerGapRing = "color-picker-gap-ring"sv;
		constexpr static auto colorPickerGapBesideRing = "color-picker-gap-beside-ring"sv;
		constexpr static auto colorPickerGapBetweenRings = "color-picker-gap-between-rings"sv;
		constexpr static auto colorPickerGapBeside = "color-picker-gap-beside"sv;

		constexpr static auto cascadeTrack = "cascade-track"sv;
		constexpr static auto cascadeAxis = "cascade-axis"sv;
		constexpr static auto cascadeSegment = "cascade-segment"sv;
		constexpr static auto cascadeSegmentAlt = "cascade-segment-alt"sv;
		constexpr static auto cascadeSegmentFar = "cascade-segment-far"sv;
		constexpr static auto cascadeSegmentFarAlt = "cascade-segment-far-alt"sv;
		constexpr static auto cascadeBorder = "cascade-border"sv;
		constexpr static auto cascadeBorderMixed = "cascade-border-mixed"sv;
		constexpr static auto cascadeLabel = "cascade-label"sv;
		constexpr static auto cascadeEndText = "cascade-end-text"sv;

		constexpr static auto directionGlobe = "direction-globe"sv;
		constexpr static auto directionGlobeFace = "direction-globe-face"sv;
		constexpr static auto directionGlobeGrid = "direction-globe-grid"sv;
		constexpr static auto directionGlobeNeedle = "direction-globe-needle"sv;
		constexpr static auto directionGlobeNeedleBack = "direction-globe-needle-back"sv;
		constexpr static auto directionGlobeDot = "direction-globe-dot"sv;
		constexpr static auto directionGlobeDotBack = "direction-globe-dot-back"sv;
		constexpr static auto directionGlobeDotMixed = "direction-globe-dot-mixed"sv;
		constexpr static auto directionGlobeLabel = "direction-globe-label"sv;
		constexpr static auto directionGap = "direction-gap"sv;
		constexpr static auto directionNumberLabel = "direction-number-label"sv;

		constexpr static auto dialogScrim = "dialog-scrim"sv;
		constexpr static auto dialogCard = "dialog-card"sv;

		constexpr static auto notificationHistory = "notification-history"sv;
		constexpr static auto toastInfo = "toast-info"sv;
		constexpr static auto toastSuccess = "toast-success"sv;
		constexpr static auto toastWarning = "toast-warning"sv;
		constexpr static auto toastError = "toast-error"sv;
		constexpr static auto toastInfoIcon = "toast-info-icon"sv;
		constexpr static auto toastSuccessIcon = "toast-success-icon"sv;
		constexpr static auto toastWarningIcon = "toast-warning-icon"sv;
		constexpr static auto toastErrorIcon = "toast-error-icon"sv;
	};

	[[nodiscard]] constexpr ButtonKeys buttonKeys(const ButtonVariant variant_, const ButtonSize size_) noexcept {
		using N = UikitComponentNames;
		const auto small = size_ == ButtonSize::eSmall;
		const auto pad = small ? N::buttonPadSmall : N::buttonPad;

		if (variant_ == ButtonVariant::eSecondary) {
			return small ? ButtonKeys { N::buttonSmall, N::buttonTextSmall, pad } : ButtonKeys { N::button, N::buttonText, pad };

		} else if (variant_ == ButtonVariant::ePrimary) {
			return small ?
				ButtonKeys { N::primaryButtonSmall, N::primaryButtonTextSmall, pad } :
				ButtonKeys { N::primaryButton, N::primaryButtonText, pad };

		} else if (variant_ == ButtonVariant::eDestructive) {
			return small ?
				ButtonKeys { N::destructiveButtonSmall, N::destructiveButtonTextSmall, pad } :
				ButtonKeys { N::destructiveButton, N::destructiveButtonText, pad };

		} else if (variant_ == ButtonVariant::eGhost) {
			return small ?
				ButtonKeys { N::ghostButtonSmall, N::ghostButtonTextSmall, pad } :
				ButtonKeys { N::ghostButton, N::ghostButtonText, pad };

		} else {
			std::unreachable();
		}
	}

	[[nodiscard]] constexpr LabelKeys badgeKeys(const Tone tone_) noexcept {
		using N = UikitComponentNames;

		if (tone_ == Tone::eNeutral || tone_ == Tone::eGrey) {
			return LabelKeys { N::badge, N::badgeText };

		} else if (tone_ == Tone::eBad) {
			return LabelKeys { N::badgeBad, N::badgeBadText };

		} else if (tone_ == Tone::eWarn) {
			return LabelKeys { N::badgeWarn, N::badgeWarnText };

		} else if (tone_ == Tone::eOk) {
			return LabelKeys { N::badgeOk, N::badgeOkText };

		} else if (tone_ == Tone::eInfo) {
			return LabelKeys { N::badgeInfo, N::badgeInfoText };

		} else {
			std::unreachable();
		}
	}

	[[nodiscard]] constexpr StringView dotKey(const Tone tone_) noexcept {
		using N = UikitComponentNames;

		if (tone_ == Tone::eNeutral || tone_ == Tone::eGrey) {
			return N::dot;

		} else if (tone_ == Tone::eOk) {
			return N::dotOk;

		} else if (tone_ == Tone::eWarn) {
			return N::dotWarn;

		} else if (tone_ == Tone::eBad) {
			return N::dotBad;

		} else if (tone_ == Tone::eInfo) {
			return N::dotInfo;

		} else {
			std::unreachable();
		}
	}

	[[nodiscard]] constexpr LabelKeys noticeKeys(const Tone tone_) noexcept {
		using N = UikitComponentNames;

		if (tone_ == Tone::eWarn) {
			return LabelKeys { N::noticeWarn, N::noticeWarnText };

		} else if (tone_ == Tone::eBad) {
			return LabelKeys { N::noticeBad, N::noticeBadText };

		} else if (tone_ == Tone::eInfo) {
			return LabelKeys { N::noticeInfo, N::noticeInfoText };

		} else {
			// notices have no ok style; ok reads as neutral
			return LabelKeys { N::noticeGrey, N::noticeGreyText };
		}
	}
}
