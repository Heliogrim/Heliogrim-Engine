#pragma once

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
}
