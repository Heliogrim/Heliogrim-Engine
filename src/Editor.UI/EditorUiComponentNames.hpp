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

		constexpr static auto tabIcon = "tab-icon"sv;
		constexpr static auto panelPlaceholder = "panel-placeholder"sv;
		constexpr static auto statusFooter = "status-footer"sv;
		constexpr static auto viewportStat = "viewport-stat"sv;

		constexpr static auto popover = "popover"sv;
		constexpr static auto tooltip = "tooltip"sv;
	};
}
