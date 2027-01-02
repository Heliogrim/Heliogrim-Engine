#pragma once

#include "PermissionLevel.hpp"
#include "SafePoint.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent.Protocol;
import Engine.Cli;
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	struct CommandContext;

	struct CommandEntry {
		StringView name;
		StringView help;
		/** Help of this command, rendered from its declaration. */
		String usage;
		/** The parameters of `usage`, in declaration order. */
		Vector<engine::cli::HelpEntry> parameters;
		PermissionLevel level = PermissionLevel::eOutward;
		bool needsSafePoint = true;
		/** Parses the tokens after the command name, then runs the handler. */
		std::function<RunResult(std::span<const StringView>, ref<const SafePoint>, ref<const CommandContext>)> invoke;
	};
}
