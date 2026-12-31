#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	/* One line with name and type of the subject, above the sections; nothing while the name is empty. */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makePropertyHead(
		engine::reflow::Source<String> name_,
		engine::reflow::Source<String> type_
	);
}
