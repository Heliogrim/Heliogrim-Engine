#pragma once

#include "HeadActions.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/* A text which follows the source, set at once as well. */
	[[nodiscard]] extern sptr<engine::reflow::uikit::Text> makeBoundText(
		StringView class_,
		ref<const engine::reflow::Source<String>> source_
	);

	/* One line with name and type of the actor and its buttons, above the sections; nothing while the name is empty. */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makePropertyHead(
		engine::reflow::Source<String> name_,
		engine::reflow::Source<String> type_,
		engine::reflow::Source<bool> locked_,
		HeadActions actions_,
		wptr<engine::reflow::uikit::TooltipService> tooltips_
	);
}
