#pragma once

#include "NoticeAction.hpp"
#include "NoticeOrigin.hpp"
#include "NoticeProgress.hpp"
#include "NoticeSeverity.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow::uikit {
	struct Notice {
		u64 id;
		NoticeSeverity severity;
		NoticeOrigin origin;
		String title;
		String description;
		/** At most 2 (P17), extras are dropped */
		Vector<NoticeAction> actions;
		sptr<NoticeProgress> progress;
		String group;
		u32 count = 1;
		/** Display only, the fade clock is armed by tick */
		std::chrono::steady_clock::time_point posted;
	};
}
