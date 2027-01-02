#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Common;
#endif

namespace hg::editor::agent {
	/** One page of Markdown that lists every command of `registry_`, sorted by name. */
	[[nodiscard]] String renderCommandSheet(ref<const CommandRegistry> registry_);

	/** The `SKILL.md` of the agent skill; holds the command sheet of `registry_`. */
	[[nodiscard]] String renderAgentSkill(ref<const CommandRegistry> registry_);
}
