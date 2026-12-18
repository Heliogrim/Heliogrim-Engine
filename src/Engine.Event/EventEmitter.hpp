#pragma once

#include <Engine.Common/__macro.hpp>

#include "Event.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Asserts;
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg {
	/** The event emitter */
	class macro_novtable EventEmitter {
	public:
		/**
		 * The data type for the listener handle to remove listener from emitter
		 */
		using handle_type = u64;

	public:
		constexpr virtual ~EventEmitter() noexcept = default;
	};

	/**
	 * Listener registry shared by the stateful and stateless emitter.
	 *
	 * @details Holds no lock while a listener runs, so a listener may park and resume on another thread, and may
	 *	call on() or remove() on its own emitter. A running call is recorded as {context, handle} in _active.
	 *
	 * @note The snapshot holds handles only; a call takes its own listener reference together with its _active entry
	 *	and drops it right after the call, so the captured state of a removed listener lives until its last running
	 *	call returned. remove() never blocks and starts no new call; waitIdle() waits for the running ones.
	 *
	 * @warning The emitter must outlive every emit() call on it, not only every remove().
	 */
	template <typename FunctionType_>
	class EmitterCore {
	public:
		using handle_type = EventEmitter::handle_type;
		using function_type = FunctionType_;

	private:
		/** Running fiber when on one, else the thread id; the other field stays zero. */
		struct Context {
			ptr<engine::scheduler::fiber::Fiber> fiber;
			engine::scheduler::thread::thread_id thread;

			[[nodiscard]] bool operator==(ref<const Context>) const noexcept = default;
		};

		struct Active {
			Context ctx;
			handle_type handle;
		};

		/** Releases the active entry on every exit path, including a throwing listener */
		class ActiveGuard {
		public:
			ActiveGuard(ref<EmitterCore> core_, ref<const Active> active_, ref<sptr<function_type>> fn_) noexcept :
				_core(core_),
				_active(active_),
				_fn(fn_) {}

			ActiveGuard(ref<const ActiveGuard>) = delete;

			~ActiveGuard() noexcept {
				// Drop the listener reference while still registered as running, so waitIdle() cannot return before it.
				_fn.reset();

				withLock(
					_core._mtx,
					[this] {
						const auto it = FindIf(
							_core._active,
							[this](ref<const Active> entry_) { return entry_.ctx == _active.ctx && entry_.handle == _active.handle; }
						);
						if (it != _core._active.end()) {
							_core._active.erase(it);
						}
					}
				);
			}

		private:
			ref<EmitterCore> _core;
			Active _active;
			ref<sptr<function_type>> _fn;
		};

	public:
		EmitterCore() = default;

		EmitterCore(ref<const EmitterCore>) = delete;

		~EmitterCore() noexcept {
			// A running call here means the emitter is destroyed during an emit.
			if (withLock(_mtx, [this] { return not _active.empty(); })) {
				::hg::panic("EmitterCore destroyed during an emit");
			}
		}

	private:
		concurrent::SpinMutex _mtx {};
		handle_type _lhc = 0;
		std::unordered_map<handle_type, sptr<function_type>> _listener {};
		Vector<Active> _active {};

	public:
		[[nodiscard]] handle_type on(mref<function_type> fnc_) {
			auto fn = make_sptr<function_type>(std::move(fnc_));

			return withLock(
				_mtx,
				[&] {
					const auto handle = ++_lhc;
					_listener.emplace(handle, std::move(fn));
					return handle;
				}
			);
		}

		/**
		 * Removes a listener; never blocks.
		 *
		 * @details No call of the handle starts after remove() returned. Calls already running finish on their own
		 *	reference to the listener, so its captured state stays alive until the last of them returns. A listener may
		 *	remove itself or a sibling. Use waitIdle() when state the listener reaches without owning is about to be freed.
		 */
		bool remove(const handle_type handle_) noexcept {
			auto dead = sptr<function_type> {};

			return withLock(
				_mtx,
				[&] {
					const auto it = _listener.find(handle_);
					if (it == _listener.end()) {
						return false;
					}

					dead = std::move(it->second);
					_listener.erase(it);
					return true;
				}
			);
		}

		/**
		 * Waits until no call of the handle is running; the captured state of a removed listener is released by then.
		 *
		 * @details For callers about to free state the listener reaches without owning it, after remove(handle_).
		 *	Never call it from a listener of this emitter (asserted: the caller must have no running call here, it
		 *	would wait for itself or deadlock against a sibling waiting for it). Do not hold a lock a listener
		 *	needs while waiting. Polls with yield().
		 *
		 *	The assert only detects a call from a listener of this emitter; a waitIdle reached through a nested emit
		 *	from another emitter's listener is not caught.
		 */
		void waitIdle(const handle_type handle_) noexcept {
			const auto ctx = currentContext();

			if (withLock(_mtx, [&] { return isActiveOn(ctx); })) {
				::hg::panic("EmitterCore::waitIdle called from a listener of this emitter");
			}

			// shortcut: polls with yield; off-fiber on a worker with one worker it never returns. Upgrade to a parked wait if a caller needs that.
			while (withLock(_mtx, [&] { return isActive(handle_); })) {
				yieldContext();
			}
		}

		/**
		 * Calls invoke_ with every listener registered at the time of the call, until it returns false.
		 */
		template <typename Invoke_>
		void forEach(Invoke_&& invoke_) {
			// Handles only: a listener not yet reached must not be kept alive by the snapshot.
			auto snapshot = Vector<handle_type> {};

			withLock(
				_mtx,
				[&] {
					snapshot.reserve(_listener.size());
					TransformTo(_listener, std::back_inserter(snapshot), [](const auto& entry_) { return entry_.first; });
				}
			);

			const auto ctx = currentContext();

			for (const auto handle : snapshot) {
				// Taking the reference and registering the call happen together, so remove() sees either neither or both.
				auto fn = sptr<function_type> {};
				const auto found = withLock(
					_mtx,
					[&] {
						const auto it = _listener.find(handle);
						if (it == _listener.end()) {
							return false;
						}

						fn = it->second;
						_active.push_back(Active { ctx, handle });
						return true;
					}
				);
				if (not found) {
					continue;
				}

				const auto guard = ActiveGuard { *this, Active { ctx, handle }, fn };
				if (not invoke_(*fn)) {
					break;
				}
			}
		}

	private:
		[[nodiscard]] static Context currentContext() noexcept {
			auto* fiber = engine::scheduler::fiber::self::current();
			return fiber != nullptr ? Context { fiber, 0 } : Context { nullptr, engine::scheduler::thread::self::getId() };
		}

		static void yieldContext() {
			if (engine::scheduler::fiber::self::current() != nullptr) {
				engine::scheduler::fiber::self::yield();
			} else {
				engine::scheduler::thread::self::yield();
			}
		}

		/** A call of the handle is running. */
		[[nodiscard]] bool isActive(const handle_type handle_) const noexcept {
			return std::ranges::any_of(_active, [handle_](ref<const Active> entry_) { return entry_.handle == handle_; });
		}

		/** A call of any handle is running on the context. */
		[[nodiscard]] bool isActiveOn(ref<const Context> ctx_) const noexcept {
			return std::ranges::any_of(_active, [&ctx_](ref<const Active> entry_) { return entry_.ctx == ctx_; });
		}
	};

	template <IsStatefulEvent EventType_>
	struct StatefulEventExecutor {
		void operator()(cref<std::function<void(ref<EventType_>)>> fnc_, ref<EventType_> event_) const {
			fnc_(event_);
		}
	};

	/**
	 * A stateful event emitter.
	 *
	 * @author Julius
	 * @date 18.01.2020
	 *
	 * @warning The emitter must outlive every emit() call on it, not only every remove().
	 */
	template <IsStatefulEvent EventType_, typename ExecutorType_ = StatefulEventExecutor<EventType_>>
	class StatefulEventEmitterBase :
		public EventEmitter,
		private ExecutorType_ {
	public:
		/**
		 * Type of the callback function to invoke
		 */
		using function_type = std::function<void(ref<EventType_>)>;

	public:
		StatefulEventEmitterBase() = default;

		~StatefulEventEmitterBase() override = default;

	public:
		/**
		 * Register a listener function and returns a handle
		 *
		 * @param  fnc_ The function.
		 *
		 * @returns An u64.
		 */
		u64 on(mref<std::function<void(ref<EventType_>)>> fnc_) {
			return _core.on(std::move(fnc_));
		}

		/**
		 * Removes a listener by the given handle
		 *
		 * @details Never blocks; the listener is not started again once this returned, running calls finish on
		 *	their own reference. A listener may remove itself or a sibling. To free state the listener reaches
		 *	without owning, follow it with waitIdle() outside any listener.
		 *
		 * @param  handle_ The handle to remove.
		 *
		 * @returns True if the listener was registered, false otherwise.
		 */
		bool remove(cref<handle_type> handle_) noexcept {
			return _core.remove(handle_);
		}

		/**
		 * Waits until no call of the handle is running.
		 *
		 * @details For state the listener does not own. Never call it from a listener of this emitter, and do not
		 *	hold a lock a listener needs while waiting. The assert only detects a call from a listener of this emitter,
		 *	not one reached through a nested emit from another emitter's listener.
		 */
		void waitIdle(ref<const handle_type> handle_) noexcept {
			_core.waitIdle(handle_);
		}

		void emit(ptr<EventType_> event_) {
			emit(*event_);
		}

		void emit(ref<EventType_> event_) {
			_core.forEach(
				[this, &event_](ref<const function_type> fnc_) {
					ExecutorType_::operator()(fnc_, event_);
					return not event_.canceled();
				}
			);
		}

	private:
		EmitterCore<function_type> _core;
	};

	template <IsStatelessEvent EventType_>
	struct StatelessEventExecutor {
		void operator()(cref<std::function<void(cref<EventType_>)>> fnc_, cref<EventType_> event_) const {
			fnc_(event_);
		}
	};

	/**
	 * The stateless event emitter base.
	 *
	 * @author Julius
	 * @date 19.01.2020
	 *
	 * @warning The emitter must outlive every emit() call on it, not only every remove().
	 */
	template <IsStatelessEvent EventType_, typename ExecutorType_ = StatelessEventExecutor<EventType_>>
	class StatelessEventEmitterBase :
		public EventEmitter,
		private ExecutorType_ {
	public:
		/**
		 * Type of the callback function to invoke
		 */
		using function_type = std::function<void(cref<EventType_>)>;

	public:
		StatelessEventEmitterBase() = default;

		~StatelessEventEmitterBase() override = default;

	public:
		/**
		 * Register a listener function and returns a handle
		 *
		 * @param  fnc_ The function.
		 *
		 * @returns An u64.
		 */
		u64 on(mref<std::function<void(cref<EventType_>)>> fnc_) {
			return _core.on(std::move(fnc_));
		}

		/**
		 * Removes a listener by the given handle
		 *
		 * @details Never blocks; the listener is not started again once this returned, running calls finish on
		 *	their own reference. A listener may remove itself or a sibling. To free state the listener reaches
		 *	without owning, follow it with waitIdle() outside any listener.
		 *
		 * @param  handle_ The handle to remove.
		 *
		 * @returns True if the listener was registered, false otherwise.
		 */
		bool remove(cref<handle_type> handle_) noexcept {
			return _core.remove(handle_);
		}

		/**
		 * Waits until no call of the handle is running.
		 *
		 * @details For state the listener does not own. Never call it from a listener of this emitter, and do not
		 *	hold a lock a listener needs while waiting. The assert only detects a call from a listener of this emitter,
		 *	not one reached through a nested emit from another emitter's listener.
		 */
		void waitIdle(ref<const handle_type> handle_) noexcept {
			_core.waitIdle(handle_);
		}

		void emit(ptr<EventType_> event_) {
			emit(*event_);
		}

		void emit(cref<EventType_> event_) {
			_core.forEach(
				[this, &event_](ref<const function_type> fnc_) {
					ExecutorType_::operator()(fnc_, event_);
					return true;
				}
			);
		}

	private:
		EmitterCore<function_type> _core;
	};

	/** Defines an alias representing the stateful event emitter */
	template <IsStatefulEvent EventType_>
	using StatefulEventEmitter = StatefulEventEmitterBase<EventType_>;

	/** Defines an alias representing the stateless event emitter */
	template <IsStatelessEvent EventType_>
	using StatelessEventEmitter = StatelessEventEmitterBase<EventType_>;
}
