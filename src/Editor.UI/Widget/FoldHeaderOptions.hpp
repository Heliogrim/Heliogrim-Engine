#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	enum class FoldStyle {
		eSection,
		eAdvanced
	};

	struct FoldHeaderOptions {
		FoldStyle style = FoldStyle::eSection;
		String title;
		SharedPtr<engine::reflow::Widget> icon;
		String trailing;
	};
}
