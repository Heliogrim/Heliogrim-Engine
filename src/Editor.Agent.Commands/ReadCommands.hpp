#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Common;
#endif

namespace hg::editor::agent {
	void registerFindCommand(ref<CommandRegistry> registry_);

	void registerTreeCommand(ref<CommandRegistry> registry_);

	void registerSelectionCommand(ref<CommandRegistry> registry_);

	void registerDescribeCommand(ref<CommandRegistry> registry_);

	void registerRefsFromCommand(ref<CommandRegistry> registry_);

	void registerRefsToCommand(ref<CommandRegistry> registry_);

	void registerValidateCommand(ref<CommandRegistry> registry_);

	void registerProblemsCommand(ref<CommandRegistry> registry_);

	void registerFixListCommand(ref<CommandRegistry> registry_);

	void registerSettingsListCommand(ref<CommandRegistry> registry_);

	void registerLogCommand(ref<CommandRegistry> registry_);
}
