#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor::ui {
	/**
	 * Component style keys only the editor sets and styles; the uikit's own keys are in UikitComponentNames.
	 */
	struct EditorUiComponentNames {
		constexpr static auto assetTile = "asset-tile"sv;
		constexpr static auto menuItem = "menu-item"sv;
		constexpr static auto menuIcon = "menu-icon"sv;
		constexpr static auto menuIconDanger = "menu-icon-danger"sv;
		constexpr static auto menuIconSlot = "menu-icon-slot"sv;
		constexpr static auto menuRowPad = "menu-row-pad"sv;
		constexpr static auto menuRowGap = "menu-row-gap"sv;
		constexpr static auto menuSpacer = "menu-spacer"sv;

		constexpr static auto headerBar = "header-bar"sv;
		constexpr static auto headerMenuText = "header-menu-text"sv;
		constexpr static auto ctrlkField = "ctrlk-field"sv;
		constexpr static auto ctrlkText = "ctrlk-text"sv;
		constexpr static auto windowButton = "window-button"sv;
		constexpr static auto windowCloseButton = "window-close-button"sv;
		constexpr static auto windowGlyph = "window-glyph"sv;

		constexpr static auto tabIcon = "tab-icon"sv;
		constexpr static auto panelPlaceholder = "panel-placeholder"sv;
		constexpr static auto shellBase = "shell-base"sv;
		constexpr static auto statusFooter = "status-footer"sv;
		constexpr static auto statusFooterDivider = "status-footer-divider"sv;
		constexpr static auto statusFooterText = "status-footer-text"sv;
		constexpr static auto viewportStat = "viewport-stat"sv;

		constexpr static auto kitGalleryCaption = "kit-gallery-caption"sv;
		constexpr static auto popover = "popover"sv;
	};
}
