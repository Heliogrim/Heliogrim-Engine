#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::editor::agent {
	/** Runs work_ off the calling thread, e.g. posts it to the main thread. Must not block. */
	using DispatchFunction = std::function<void(std::function<void()> work_)>;
}
