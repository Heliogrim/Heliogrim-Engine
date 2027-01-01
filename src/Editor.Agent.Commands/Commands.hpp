#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
#endif

namespace hg::editor::agent {
	/** Adds `status` and `help`, both read level; `status` runs in the safe point. */
	void registerCommands(ref<CommandRegistry> registry_);
}
