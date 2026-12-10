#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	struct NoticeAction {
		String label;
		std::function<void()> run;
	};
}
