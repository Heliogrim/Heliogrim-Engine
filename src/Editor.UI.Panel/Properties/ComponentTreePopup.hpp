#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::editor::ui {
	class ComponentTree;
	class PropertyModel;
}

namespace hg::editor::ui {
	/* What the "+N" chip opens; whoever holds this closes it. */
	struct ComponentTreePopup {
		std::weak_ptr<PropertyModel> model;
		wptr<engine::reflow::Widget> panel;
		Opt<engine::reflow::PopupHandle> popup;
	};

	/**/

	/*
	 * The tree of the components below the chip, closed again when it is open. The fallback gets the
	 * focus when the chip is hidden.
	 */
	extern void openComponentTree(
		std::weak_ptr<ComponentTreePopup> state_,
		ref<const sptr<engine::reflow::Widget>> chip_,
		ref<const sptr<engine::reflow::Widget>> fallback_
	);

	/* Opens the tree below the chip. The dismiss handler runs once the popup is gone. */
	extern void showComponentTree(
		std::weak_ptr<ComponentTreePopup> state_,
		sptr<ComponentTree> tree_,
		ref<const sptr<engine::reflow::Widget>> chip_,
		std::function<void()> onDismiss_ = {}
	);

	/* False when no tree was open. */
	extern bool closeComponentTree(ref<const std::weak_ptr<ComponentTreePopup>> state_);
}
