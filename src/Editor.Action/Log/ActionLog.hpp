#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::editor {
	class Action;
}

namespace hg::editor {
	class ActionLog {
	public:
		using this_type = ActionLog;

		inline constexpr static u64 action_log_size { 50uLL };

	public:
		ActionLog();

		~ActionLog() noexcept = default;

	private:
		Deque<Arci<Action>> _log;
		Stack<Arci<Action>> _relog;

		std::atomic_uintptr_t _saveState;

	private:
		void storeLog(mref<Arci<Action>> entry_);

		Arci<Action> popLog();

		void storeUndoLog(mref<Arci<Action>> entry_);

		Arci<Action> popUndoLog();

	public:
		/**
		 * Pops the newest succeeded action to revert; call succeedUndo once it was reverted
		 *
		 * @returns A shared pointer to the reverting action
		 */
		Arci<Action> undo();

		/**
		 * Pops the most recently reverted action to apply again; call succeedReapply once it was applied
		 *
		 * @returns A shared pointer to the applying action
		 */
		Arci<Action> reapply();

	public:
		/**
		 * Logs a successfully applied fresh action and invalidates everything which was reverted before
		 */
		void succeed(mref<Arci<Action>> action_);

		void succeedUndo(mref<Arci<Action>> action_);

		void succeedReapply(mref<Arci<Action>> action_);
	};
}
