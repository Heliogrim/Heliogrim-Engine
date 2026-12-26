#include "../Action/Action.hpp"

/**/

#include <Engine.Common/__macro.hpp>

#include "ActionLog.hpp"

import Engine.Common;

using namespace hg::editor;
using namespace hg;

ActionLog::ActionLog() :
	_log(),
	_relog(),
	_saveState(0) {}

void ActionLog::storeLog(mref<Arci<Action>> entry_) {
	if (_log.size() >= action_log_size) {
		_log.pop_front();
	}

	_log.push_back(entry_);
}

Arci<Action> ActionLog::popLog() {
	if (_log.empty()) {
		return nullptr;
	}

	Arci<Action> peek { _log.back() };
	_log.pop_back();

	return peek;
}

void ActionLog::storeUndoLog(mref<Arci<Action>> entry_) {
	// Not capped here; entries come from the capped _log, and succeed() clears them.
	_relog.push(entry_);
}

Arci<Action> ActionLog::popUndoLog() {
	if (_relog.empty()) {
		return nullptr;
	}

	Arci<Action> peek { _relog.top() };
	_relog.pop();
	return peek;
}

Arci<Action> ActionLog::undo() {
	return popLog();
}

Arci<Action> ActionLog::reapply() {
	return popUndoLog();
}

void ActionLog::succeed(mref<Arci<Action>> action_) {
	storeLog(::hg::move(action_));
	// A new action invalidates everything which was reverted before.
	_relog = {};
}

void ActionLog::succeedUndo(mref<Arci<Action>> action_) {
	storeUndoLog(::hg::move(action_));
}

void ActionLog::succeedReapply(mref<Arci<Action>> action_) {
	storeLog(::hg::move(action_));
}
