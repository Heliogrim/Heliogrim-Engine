#pragma once

#include "WindowRecord.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	/** Creates and destroys the native side of secondary windows; injectable, the shell never destroys a window itself. */
	struct ShellWindowFactory {
		/** Creates the window for a record (the shell places it); nullptr: the window cannot be opened. */
		std::function<sptr<engine::reflow::Window>(const StringView windowId_, ref<const WindowRecord> record_)> open;
		/** Run time path: takes ownership of the unhooked window and its area, destroys them later. */
		std::function<void(mref<sptr<engine::reflow::Window>>, mref<sptr<engine::reflow::uikit::DockArea>>)> close;
		/** Shutdown path: destroys the window now. */
		std::function<void(mref<sptr<engine::reflow::Window>>)> closeNow;
		/** Runs a job later, outside the calling input handler (it may park its fiber); unset: runs inline. */
		std::function<void(std::function<void()>)> post;
	};
}
