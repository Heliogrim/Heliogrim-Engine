#pragma once

#include "Approval.hpp"
#include "CommandRegistry.hpp"
#include "Dispatch.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Agent.Protocol;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace hg::editor::agent {
	/**
	 * Serves the agent protocol on the pipe of a project: one thread, one client at a time.
	 * That thread only does I/O; approval_ and dispatch_ are called on it. start() at most once.
	 */
	class PipeEndpoint final {
	public:
		using this_type = PipeEndpoint;

		constexpr static auto defaultApprovalLimit = connectApprovalLimit;

		constexpr static auto defaultIdleLimit = std::chrono::milliseconds { 30'000 };

	public:
		PipeEndpoint(
			std::filesystem::path projectRoot_,
			CommandRegistry registry_,
			ApprovalFunction approval_,
			DispatchFunction dispatch_,
			const std::chrono::milliseconds approvalLimit_ = defaultApprovalLimit,
			const std::chrono::milliseconds idleLimit_ = defaultIdleLimit
		);

		PipeEndpoint(ref<const this_type>) = delete;

		~PipeEndpoint();

	public:
		ref<this_type> operator=(ref<const this_type>) = delete;

	private:
		struct State;

	private:
		uptr<State> _state;

	public:
		/** Takes the pipe name; fails if another endpoint holds it. */
		[[nodiscard]] Result<void, engine::diag::Diagnostic> start();

		/** Cancels pending I/O and joins the thread. Waits for no approval and no dispatched work. */
		void stop();
	};
}
