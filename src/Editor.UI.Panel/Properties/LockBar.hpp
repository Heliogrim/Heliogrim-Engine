#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui {
	/* Says below the head which actor the panel is locked to; takes no room while not locked. */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makeLockBar(
		engine::reflow::Source<bool> locked_,
		engine::reflow::Source<String> name_
	);
}
