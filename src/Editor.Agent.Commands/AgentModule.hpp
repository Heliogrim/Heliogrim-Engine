#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent;
import Engine.Common;
import Engine.Core;
import std;
#endif

namespace hg::editor::agent {
	inline constexpr engine::core::DependencyKey AgentDepKey = { "::hg::editor::agent::AgentModule"sv };

	/**/

	/** Serves the agent pipe of the project while the editor runs. */
	class AgentModule final :
		public engine::core::SubModule {
	public:
		using this_type = AgentModule;

	public:
		explicit AgentModule(_In_ ref<engine::Engine> engine_);

		~AgentModule() override;

	private:
		CompactSet<engine::core::SubModuleDependency> _deps;
		uptr<PipeEndpoint> _endpoint;

	public:
		[[nodiscard]] engine::core::DependencyKey moduleKey() const noexcept override;

		[[nodiscard]] ref<const CompactSet<engine::core::SubModuleDependency>> dependencies() const noexcept override;

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;
	};
}
