#pragma once

#include <Engine.Common/Sal.hpp>

#include "Log/__fwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import Engine.Core;
#endif

namespace hg::editor {
	class Action;
}

namespace hg::editor {
	inline constexpr engine::core::DependencyKey ActionDepKey = { "::hg::editor::ActionManager"sv };

	/**/

	class ActionManager :
		public engine::core::SubModule {
	public:
		using this_type = ActionManager;

	public:
		explicit ActionManager(_In_ ref<engine::Engine> engine_);

		~ActionManager() override;

	private:
		CompactSet<engine::core::SubModuleDependency> _deps;

	public:
		[[nodiscard]] engine::core::DependencyKey moduleKey() const noexcept override;

		[[nodiscard]] cref<CompactSet<engine::core::SubModuleDependency>> dependencies() const noexcept override;

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;

	private:
		uptr<ActionLog> _log;
		uptr<ActionDispatcher> _dispatcher;

		// shortcut: lock entries are never erased; a freed address reused by a new object only shares a lock (false contention, no bug), upgrade to refcounted entries when the table grows.
		mutable concurrent::FiberMutex _locksMtx;
		mutable DenseMap<std::uintptr_t, uptr<concurrent::FiberSharedMutex>> _locks;
		mutable concurrent::FiberMutex _logMtx;
		mutable concurrent::FiberMutex _historyMtx;

		// destroy() sets _stopping, then waits until every call that entered apply/undo/reapply/tryRead (parked ones included) has left.
		mutable std::atomic_bool _stopping { false };
		mutable std::atomic<u32> _inFlight { 0u };
		mutable std::atomic_bool _drainSet { false };
		mutable engine::scheduler::Signal _drained {};

		concurrent::ApplyQueue<std::function<void()>> _edits;

	public:
		/**
		 * Action bodies must not call apply (nested claims deadlock); use applyDeferred or call a sub-action's apply() inline.
		 */
		Result<void, std::runtime_error> apply(_In_ mref<Arci<Action>> action_) const;

		template <CompleteType ActionType_> requires (not std::is_same_v<ActionType_, Action>)
		Result<void, std::runtime_error> apply(_In_ mref<Arci<ActionType_>> action_) const {
			return apply(std::move(action_).template into<Action>());
		}

		Result<void, std::runtime_error> undo() const;

		Result<void, std::runtime_error> reapply() const;

	public:
		/**
		 * Runs read_ under a shared lock on key_ (the key actions use in ActionClaim::key) without waiting for the claim.
		 * Returns false, without calling read_, while an action holds or awaits the key for writing (an action without claims
		 * holds every key) or the manager is stopping. read_ must not apply an action.
		 */
		[[nodiscard]] bool tryRead(const std::uintptr_t key_, FnRef<void()> read_) const;

	public:
		/**
		 * Hands an edit of actors or levels to the next edit stage; use editor::applyEdit to wait for it.
		 * False once the manager has stopped; edit_ is not moved from then.
		 * edit_ must not throw and must not wait.
		 */
		[[nodiscard]] bool submitEdit(mref<std::function<void()>> edit_);

		/**
		 * Runs the waiting edits one at a time; called by the edit stage.
		 */
		void applyEdits();
	};
}

namespace hg::editor {
	/**
	 * Applies the action from its own task through the registered ActionManager; logs and drops it without one.
	 */
	void applyDeferred(_In_ mref<Arci<Action>> action_);

	/**
	 * As above; done_ runs on the task with the apply result, or with an error when no action manager module is present.
	 */
	void applyDeferred(_In_ mref<Arci<Action>> action_, std::function<void(ref<const Result<void, std::runtime_error>>)> done_);
}
