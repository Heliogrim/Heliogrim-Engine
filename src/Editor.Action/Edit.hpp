#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor {
	/**
	 * Runs edit_ in the next edit stage and waits for it.
	 * Call from a task, never from a stage: the stage would wait for itself.
	 * An exception of edit_ comes back as the error.
	 */
	[[nodiscard]] Result<void, std::runtime_error> applyEdit(FnRef<void()> edit_);
}
