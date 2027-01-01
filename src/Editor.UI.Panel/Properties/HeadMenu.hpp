#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	class PropertyModel;
	class SectionRegistry;
}

namespace hg::editor::ui {
	/* What the "More" button of the head opens; whoever holds this closes both. */
	struct HeadMenu {
		std::weak_ptr<PropertyModel> model;
		std::weak_ptr<SectionRegistry> sections;
		wptr<engine::reflow::Widget> panel;
		Opt<engine::reflow::PopupHandle> menu;
		Opt<engine::reflow::uikit::DialogHandle> dialog;
	};

	/**/

	/* Expand all, collapse all and reset all, the reset only after a dialog. */
	extern void openMoreMenu(std::weak_ptr<HeadMenu> state_, ref<const sptr<engine::reflow::Widget>> button_);
}
