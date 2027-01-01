#pragma once

#include "AgentSession.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	/** Of a client that gave none. */
	inline constexpr StringView defaultClientName = "unnamed client";

	/** The sessions of this process. Not thread-safe. */
	class SessionTable final {
	private:
		Vector<AgentSession> _sessions;

	public:
		/** The result stays valid until the next open. */
		[[nodiscard]] ref<const AgentSession> open(const StringView clientName_, const PermissionLevel granted_);

		/** Null for an unknown token. */
		[[nodiscard]] ptr<const AgentSession> find(const StringView token_) const noexcept;
	};
}
