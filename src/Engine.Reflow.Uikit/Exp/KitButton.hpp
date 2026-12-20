#pragma once

#include "ActionButton.hpp"
#include "../UikitComponentNames.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	struct KitButtonOptions {
		ButtonVariant variant = ButtonVariant::eSecondary;
		ButtonSize size = ButtonSize::eDefault;
		String label;
		SharedPtr<Widget> icon = nullptr;
		std::function<void()> onClick;
	};

	/**
	 * Button of the kit: variant and size pick the theme keys; the label keeps its height and never shrinks.
	 */
	[[nodiscard]] extern SharedPtr<ActionButton> makeKitButton(mref<KitButtonOptions> options_);
}
