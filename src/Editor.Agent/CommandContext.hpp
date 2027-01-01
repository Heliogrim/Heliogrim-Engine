#pragma once

#include "CommandEntry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** What a handler with a third parameter learns about its call. */
	struct CommandContext {
		std::span<const CommandEntry> commands;
		StringView clientName;
		StringView projectRoot;
	};
}
