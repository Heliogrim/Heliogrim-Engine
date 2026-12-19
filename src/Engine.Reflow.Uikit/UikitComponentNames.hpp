#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::reflow::uikit {
	/**
	 * Component style keys the uikit widgets set on their surfaces; a theme styles them by these names.
	 */
	struct UikitComponentNames {
		constexpr static auto button = "button"sv;
		constexpr static auto ghostButton = "ghost-button"sv;

		constexpr static auto tab = "tab"sv;
		constexpr static auto tabStack = "tab-stack"sv;
		constexpr static auto tabTitle = "tab-title"sv;
		constexpr static auto tabSlot = "tab-slot"sv;
		constexpr static auto tabDirty = "tab-dirty"sv;
		constexpr static auto tabClose = "tab-close"sv;
		constexpr static auto island = "island"sv;
		constexpr static auto islandDivider = "island-divider"sv;
		constexpr static auto islandAction = "island-action"sv;
		constexpr static auto splitHandle = "split-handle"sv;
		constexpr static auto edgeStrip = "edge-strip"sv;
		constexpr static auto treeRow = "tree-row"sv;

		constexpr static auto field = "field"sv;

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
}
