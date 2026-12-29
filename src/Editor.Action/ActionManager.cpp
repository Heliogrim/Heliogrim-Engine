#include "Action/Action.hpp"

/**/

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/ThreadSafety.hpp>

#include "ActionManager.hpp"
#include "Log/ActionDispatcher.hpp"
#include "Log/ActionLog.hpp"

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Logging;
import Engine.Scheduler;
import std;

using namespace hg::editor;
using namespace hg;

namespace {
	/**
	 * The mutex of a claim key, created on first use.
	 */
	[[nodiscard]] ref<concurrent::FiberSharedMutex> claimMutex(
		ref<concurrent::FiberMutex> locksMtx_,
		ref<DenseMap<std::uintptr_t, uptr<concurrent::FiberSharedMutex>>> locks_,
		const std::uintptr_t key_
	);

	/**
	 * Holds the global key plus the declared claims, locked in ascending key order and released in reverse.
	 */
	class ClaimGuard {
	public:
		using Lock = std::variant<
			concurrent::UniqueLock<concurrent::FiberSharedMutex>,
			concurrent::SharedLock<concurrent::FiberSharedMutex>
		>;

		ClaimGuard(
			ref<concurrent::FiberMutex> locksMtx_,
			ref<DenseMap<std::uintptr_t, uptr<concurrent::FiberSharedMutex>>> locks_,
			mref<Vector<ActionClaim>> claims_
		) {
			// Global key 0: shared when claims were declared, exclusive otherwise; an explicit exclusive key-0 claim stays exclusive.
			const auto declared = not claims_.empty();
			const auto exclusive = std::ranges::any_of(
				claims_,
				[](const ActionClaim& claim_) { return claim_.key == 0uLL && claim_.mode == ResourceAccessMode::eReadWrite; }
			);
			std::erase_if(claims_, [](const ActionClaim& claim_) { return claim_.key == 0uLL; });
			claims_.push_back(
				ActionClaim { 0uLL, declared && not exclusive ? ResourceAccessMode::eRead : ResourceAccessMode::eReadWrite }
			);

			// Write sorts first within a key, so unique keeps the stronger claim.
			std::ranges::sort(
				claims_,
				[](const ActionClaim& l_, const ActionClaim& r_) {
					return l_.key != r_.key ? l_.key < r_.key : l_.mode > r_.mode;
				}
			);
			const auto dup = std::ranges::unique(claims_, [](const ActionClaim& l_, const ActionClaim& r_) { return l_.key == r_.key; });
			claims_.erase(dup.begin(), dup.end());

			_held.reserve(claims_.size());
			for (const auto& claim : claims_) {
				auto& mtx = claimMutex(locksMtx_, locks_, claim.key);
				if (claim.mode == ResourceAccessMode::eReadWrite) {
					_held.emplace_back(std::in_place_type<concurrent::UniqueLock<concurrent::FiberSharedMutex>>, mtx);
				} else {
					_held.emplace_back(std::in_place_type<concurrent::SharedLock<concurrent::FiberSharedMutex>>, mtx);
				}
			}
		}

		ClaimGuard(const ClaimGuard&) = delete;

		~ClaimGuard() {
			while (not _held.empty()) {
				_held.pop_back();
			}
		}

	private:
		Vector<Lock> _held;
	};

	/**
	 * Counts a call as in flight from before its first lock until after its last release.
	 */
	struct InFlight {
		InFlight(ref<std::atomic<u32>> count_, ref<std::atomic_bool> drainSet_, ref<engine::scheduler::Signal> drained_, cref<std::atomic_bool> stopping_) :
			count(count_),
			drainSet(drainSet_),
			drained(drained_),
			stopping(stopping_) {
			count.fetch_add(1u);
		}

		InFlight(const InFlight&) = delete;

		~InFlight() {
			// Pairs with destroy(): either it sees our increment, or we see _stopping here.
			if (count.fetch_sub(1u) == 1u && stopping.load() && not drainSet.exchange(true)) {
				drained.set();
			}
		}

		ref<std::atomic<u32>> count;
		ref<std::atomic_bool> drainSet;
		ref<engine::scheduler::Signal> drained;
		cref<std::atomic_bool> stopping;
	};

	[[nodiscard]] Unexpected<std::runtime_error> stoppedError() {
		return Unexpected { std::runtime_error { "action manager stopped" } };
	}
}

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

void ActionManager::stop() {
	// Runs between frames, before the universes go: the waiting edits still find theirs.
	_edits.close([](mref<std::function<void()>> edit_) { edit_(); });
}

void ActionManager::destroy() {
	// TODO: if (_log && _log->hasPendingState())

	if (_log == nullptr && _dispatcher == nullptr) {
		return;
	}

	_stopping.store(true);
	// Without a stop() before, an action would wait for its edit forever.
	ActionManager::stop();
	if (_inFlight.load() != 0u) {
		_drained.wait();
	}
	_dispatcher.reset();
	_log.reset();
}

Result<void, std::runtime_error> ActionManager::apply(mref<Arci<Action>> action_) const {

	InFlight inFlight { _inFlight, _drainSet, _drained, _stopping };
	if (_stopping.load()) {
		return stoppedError();
	}

	Vector<ActionClaim> claims {};
	action_->claims(claims);
	ClaimGuard guard { _locksMtx, _locks, ::hg::move(claims) };

	if (_stopping.load()) {
		return stoppedError();
	}

	const auto result = _dispatcher->apply(clone(action_));

	if (result.has_value()) {
		concurrent::UniqueLock<concurrent::FiberMutex> lck { _logMtx };
		_log->succeed(std::move(action_));
		return result;
	}

	/**/

	const auto revokeResult = _dispatcher->revoke(clone(action_));
	if (not revokeResult.has_value()) {
		IM_CORE_ERROR("Failed to recover from invalid state after failed action.");
		::hg::panic();
	}

	return result;
}

Result<void, std::runtime_error> ActionManager::undo() const {

	InFlight inFlight { _inFlight, _drainSet, _drained, _stopping };
	concurrent::UniqueLock<concurrent::FiberMutex> history { _historyMtx };

	if (_stopping.load()) {
		return stoppedError();
	}

	auto action = [this] {
		concurrent::UniqueLock<concurrent::FiberMutex> lck { _logMtx };
		return _log->undo();
	}();
	if (action == nullptr) {
		IM_CORE_WARN("Tried to revert on empty action log.");
		return Unexpected { std::runtime_error { "Tried to revert on empty action log." } };
	}

	Vector<ActionClaim> claims {};
	action->claims(claims);
	ClaimGuard guard { _locksMtx, _locks, ::hg::move(claims) };

	if (_stopping.load()) {
		return stoppedError();
	}

	const auto result = _dispatcher->undo(clone(action));

	concurrent::UniqueLock<concurrent::FiberMutex> lck { _logMtx };
	if (result.has_value()) {
		_log->succeedUndo(std::move(action));

	} else {
		// Still applied, so it goes back to where undo() took it from.
		_log->succeedReapply(std::move(action));
	}

	return result;
}

Result<void, std::runtime_error> ActionManager::reapply() const {

	InFlight inFlight { _inFlight, _drainSet, _drained, _stopping };
	concurrent::UniqueLock<concurrent::FiberMutex> history { _historyMtx };

	if (_stopping.load()) {
		return stoppedError();
	}

	auto action = [this] {
		concurrent::UniqueLock<concurrent::FiberMutex> lck { _logMtx };
		return _log->reapply();
	}();
	if (action == nullptr) {
		IM_CORE_WARN("Tried to reapply on empty reverted action log.");
		return Unexpected { std::runtime_error { "Tried to reapply on empty reverted action log." } };
	}

	Vector<ActionClaim> claims {};
	action->claims(claims);
	ClaimGuard guard { _locksMtx, _locks, ::hg::move(claims) };

	if (_stopping.load()) {
		return stoppedError();
	}

	const auto result = _dispatcher->apply(clone(action));

	if (result.has_value()) {
		concurrent::UniqueLock<concurrent::FiberMutex> lck { _logMtx };
		_log->succeedReapply(std::move(action));
		return result;
	}

	/**/

	const auto revokeResult = _dispatcher->revoke(clone(action));
	if (not revokeResult.has_value()) {
		IM_CORE_ERROR("Failed to recover from invalid state after failed reapply of action.");
		::hg::panic();
	}

	return result;
}

bool ActionManager::tryRead(const std::uintptr_t key_, FnRef<void()> read_) const {

	auto inFlight = InFlight { _inFlight, _drainSet, _drained, _stopping };
	if (_stopping.load()) {
		return false;
	}

	// Global key first, as in ClaimGuard: an action without claims holds it exclusive and may write anything.
	const auto global = concurrent::SharedLock<concurrent::FiberSharedMutex> {
		claimMutex(_locksMtx, _locks, 0uLL), concurrent::try_to_lock
	};
	if (not global) {
		return false;
	}

	const auto lock = concurrent::SharedLock<concurrent::FiberSharedMutex> { claimMutex(_locksMtx, _locks, key_), concurrent::try_to_lock };
	if (not lock) {
		return false;
	}

	read_();
	return true;
}

bool ActionManager::submitEdit(mref<std::function<void()>> edit_) {
	return _edits.submit(::hg::move(edit_));
}

void ActionManager::applyEdits() {
	_edits.apply([](mref<std::function<void()>> edit_) { edit_(); });
}

/**/

void editor::applyDeferred(mref<Arci<Action>> action_) {
	applyDeferred(::hg::move(action_), {});
}

void editor::applyDeferred(mref<Arci<Action>> action_, std::function<void(ref<const Result<void, std::runtime_error>>)> done_) {
	// Own task: apply awaits the action, which must not park the input tick inside the event emitter's lock.
	engine::scheduler::exec(
		[action = ::hg::move(action_), done = ::hg::move(done_)]() mutable {
			const auto module = engine::Engine::getEngine()->getModules().getSubModule(ActionDepKey);
			if (module == nullptr) {
				IM_CORE_WARN("Dropped deferred action: no action manager module present.");
				if (done) {
					done(Result<void, std::runtime_error> { Unexpected { std::runtime_error { "No action manager module present." } } });
				}
				return;
			}

			const auto result = static_cast<ptr<ActionManager>>(module)->apply(::hg::move(action));
			if (not result.has_value()) {
				IM_CORE_ERRORF("Deferred action failed: {}", result.error().what());
			}

			if (done) {
				done(result);
			}
		}
	);
}

/**/

namespace {
	[[nodiscard]] ref<concurrent::FiberSharedMutex> claimMutex(
		ref<concurrent::FiberMutex> locksMtx_,
		ref<DenseMap<std::uintptr_t, uptr<concurrent::FiberSharedMutex>>> locks_,
		const std::uintptr_t key_
	) {
		auto guard = concurrent::UniqueLock<concurrent::FiberMutex> { locksMtx_ };
		auto& slot = locks_[key_];
		if (slot == nullptr) {
			slot = make_uptr<concurrent::FiberSharedMutex>();
		}
		return *slot;
	}
}
