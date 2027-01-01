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
		constexpr static auto sectionHead = "section-head"sv;
		constexpr static auto sectionHeadClosed = "section-head-closed"sv;
		constexpr static auto sectionContent = "section-content"sv;
		constexpr static auto sectionTitle = "section-title"sv;
		constexpr static auto sectionTrailing = "section-trailing"sv;
		constexpr static auto sectionChevron = "section-chevron"sv;
		constexpr static auto sectionFootPad = "section-foot-pad"sv;
		constexpr static auto sectionLine = "section-line"sv;
		constexpr static auto advancedHead = "advanced-head"sv;
		constexpr static auto advancedHeadClosed = "advanced-head-closed"sv;
		constexpr static auto advancedContent = "advanced-content"sv;
		constexpr static auto advancedTitle = "advanced-title"sv;
		constexpr static auto advancedHint = "advanced-hint"sv;
		constexpr static auto advancedChevron = "advanced-chevron"sv;
		constexpr static auto componentTree = "component-tree"sv;
		constexpr static auto componentTreeContent = "component-tree-content"sv;
		constexpr static auto componentTreeGap = "component-tree-gap"sv;
		constexpr static auto componentTreeChevron = "component-tree-chevron"sv;
		constexpr static auto componentTreeLabel = "component-tree-label"sv;
		constexpr static auto componentTreeDim = "component-tree-dim"sv;
		constexpr static auto componentTreeEmpty = "component-tree-empty"sv;
		constexpr static auto componentTreeRowPad = "component-tree-row-pad"sv;
		constexpr static auto foldSurface = "fold-surface"sv;
		constexpr static auto foldGap = "fold-gap"sv;
		constexpr static auto foldChevronSlot = "fold-chevron-slot"sv;
		constexpr static auto foldChevronSlotClosed = "fold-chevron-slot-closed"sv;
		constexpr static auto propertyHead = "property-head"sv;
		constexpr static auto propertyHeadGap = "property-head-gap"sv;
		constexpr static auto propertyHeadIcon = "property-head-icon"sv;
		constexpr static auto propertyHeadName = "property-head-name"sv;
		constexpr static auto propertyHeadPad = "property-head-pad"sv;
		constexpr static auto propertyHeadType = "property-head-type"sv;
		constexpr static auto propertyHeadButtonGap = "property-head-button-gap"sv;
		constexpr static auto lockBar = "lock-bar"sv;
		constexpr static auto lockBarSurface = "lock-bar-surface"sv;
		constexpr static auto lockBarIcon = "lock-bar-icon"sv;
		constexpr static auto lockBarGap = "lock-bar-gap"sv;
		constexpr static auto lockBarText = "lock-bar-text"sv;
		constexpr static auto iconButtonGlyph = "icon-button-glyph"sv;
		constexpr static auto componentChips = "component-chips"sv;
		constexpr static auto propertySearch = "property-search"sv;
		constexpr static auto propertySearchEmpty = "property-search-empty"sv;
		constexpr static auto clickChip = "click-chip"sv;
		constexpr static auto clickChipMore = "click-chip-more"sv;
		constexpr static auto clickChipText = "click-chip-text"sv;
		constexpr static auto clickChipMoreText = "click-chip-more-text"sv;
		constexpr static auto clickChipIcon = "click-chip-icon"sv;
		constexpr static auto clickChipPad = "click-chip-pad"sv;
		constexpr static auto clickChipGap = "click-chip-gap"sv;
		constexpr static auto clickChipMoreWidth = "click-chip-more-width"sv;
	};
}
