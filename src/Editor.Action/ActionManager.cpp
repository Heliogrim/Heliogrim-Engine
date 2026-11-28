#include "Action/Action.hpp"

/**/

#include <Engine.Common/__macro.hpp>

#include "ActionManager.hpp"
#include "Log/ActionDispatcher.hpp"
#include "Log/ActionLog.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Core;
import Engine.Logging;
import Engine.Scheduler;

using namespace hg::editor;
using namespace hg;

ActionManager::ActionManager(ref<engine::Engine> engine_) :
	SubModule(std::addressof(engine_)),
	_deps(),
	_log(),
	_dispatcher() {}

ActionManager::~ActionManager() {
	ActionManager::destroy();
}

engine::core::DependencyKey ActionManager::moduleKey() const noexcept {
	return ActionDepKey;
}

cref<CompactSet<engine::core::SubModuleDependency>> ActionManager::dependencies() const noexcept {
	return _deps;
}

void ActionManager::setup() {
	_dispatcher = make_uptr<ActionDispatcher>();
	_log = make_uptr<ActionLog>();
}

void ActionManager::start() {}

void ActionManager::stop() {}

void ActionManager::destroy() {
	// TODO: if (_log && _log->hasPendingState())

	_dispatcher.reset();
	_log.reset();
}

Result<void, std::runtime_error> ActionManager::apply(mref<Arci<Action>> action_) const {

	// TODO: Check whether we need to synchronize
	_log->apply(clone(action_));
	const auto result = _dispatcher->apply(clone(action_));

	if (result.has_value()) {
		_log->succeed(std::move(action_));
		return result;
	}

	/**/

	const auto revokeResult = _dispatcher->revoke(clone(action_));
	if (not revokeResult.has_value()) {
		IM_CORE_ERROR("Failed to recover from invalid state after failed action.");
		::hg::panic();
	}

	_log->fail(std::move(action_));
	return result;
}

Result<void, std::runtime_error> ActionManager::undo() const {

	auto action = _log->undo();
	if (action == nullptr) {
		IM_CORE_WARN("Tried to revert on empty action log.");
		return Unexpected { std::runtime_error { "Tried to revert on empty action log." } };
	}

	const auto result = _dispatcher->undo(clone(action));

	if (result.has_value()) {
		_log->succeed(std::move(action));
		return result;
	}

	/**/

	// TODO: Check whether it is appropriate to revoke the action on undo!?
	::hg::todo_panic();
	//_log->fail(std::move(action));
}

Result<void, std::runtime_error> ActionManager::reapply() const {

	auto action = _log->reapply();
	if (action == nullptr) {
		IM_CORE_WARN("Tried to reapply on empty reverted action log.");
		return Unexpected { std::runtime_error { "Tried to reapply on empty reverted action log." } };
	}

	const auto result = _dispatcher->apply(clone(action));

	if (result.has_value()) {
		_log->succeed(std::move(action));
		return result;
	}

	/**/

	const auto revokeResult = _dispatcher->revoke(clone(action));
	if (not revokeResult.has_value()) {
		IM_CORE_ERROR("Failed to recover from invalid state after failed reapply of action.");
		::hg::panic();
	}

	_log->fail(std::move(action));
	return result;
}

/**/

void editor::applyDeferred(mref<Arci<Action>> action_) {
	// Own task: apply awaits the action, which must not park the input tick inside the event emitter's lock.
	engine::scheduler::exec(
		[action = ::hg::move(action_)]() mutable {
			const auto module = engine::Engine::getEngine()->getModules().getSubModule(ActionDepKey);
			if (module == nullptr) {
				IM_CORE_WARN("Dropped deferred action: no action manager module present.");
				return;
			}

			const auto result = static_cast<ptr<ActionManager>>(module.get())->apply(::hg::move(action));
			if (not result.has_value()) {
				IM_CORE_ERRORF("Deferred action failed: {}", result.error().what());
			}
		}
	);
}
