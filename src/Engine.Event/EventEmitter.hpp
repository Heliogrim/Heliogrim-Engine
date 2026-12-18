#pragma once

#include <Engine.Common/__macro.hpp>

#include "Event.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Common;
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
	 * @note The snapshot holds handles only; a call takes its listener reference together with its _active entry and
	 *	drops it right after the call, so the captured state of a removed listener is gone before remove() returns.
	 *
	 * @warning A remove() that has to wait polls with concurrent::relax(). It must not be called while holding a lock
	 *	the running listener needs, and two emitters must not remove from each other concurrently (both wait forever).
	 */
	template <typename FunctionType_>
	class EmitterCore {
	public:
		using handle_type = EventEmitter::handle_type;
		using function_type = FunctionType_;

	private:
		struct Active {
			u64 ctx;
			handle_type handle;
		};

		/** Releases the active entry on every exit path, including a throwing listener */
		class ActiveGuard {
		public:
			ActiveGuard(ref<EmitterCore> core_, const Active active_, ref<sptr<function_type>> fn_) noexcept :
				_core(core_),
				_active(active_),
				_fn(fn_) {}

			ActiveGuard(ref<const ActiveGuard>) = delete;

			~ActiveGuard() {
				// Drop the listener reference while still registered as running, so remove() cannot return before it.
				_fn.reset();

				concurrent::SpinLock lck { _core._mtx };
				const auto it = FindIf(
					_core._active,
					[this](ref<const Active> entry_) {
						return entry_.ctx == _active.ctx && entry_.handle == _active.handle;
					}
				);
				if (it != _core._active.end()) {
					_core._active.erase(it);
				}
			}

		private:
			ref<EmitterCore> _core;
			Active _active;
			ref<sptr<function_type>> _fn;
		};

	public:
		EmitterCore() = default;

		EmitterCore(ref<const EmitterCore>) = delete;

		~EmitterCore() {
			concurrent::SpinLock lck { _mtx };

			// A running call here means the emitter is destroyed during an emit.
			::hg::assertrt(_active.empty());
		}

	public:
		[[nodiscard]] handle_type on(mref<function_type> fnc_) {
			auto fn = make_sptr<function_type>(std::move(fnc_));

			concurrent::SpinLock lck { _mtx };
			const auto handle = ++_lhc;
			_listener.emplace(handle, std::move(fn));
			return handle;
		}

		/**
		 * Removes a listener; unless called from inside an emit of this emitter on the same execution context,
		 * returns only once no call of the handle is running, and the handle never runs again.
		 */
		bool remove(const handle_type handle_) {
			const auto ctx = concurrent::executionContextId();

			bool erased = false;
			sptr<function_type> dead {};
			{
				concurrent::SpinLock lck { _mtx };

				const auto it = _listener.find(handle_);
				if (it != _listener.end()) {
					dead = std::move(it->second);
					_listener.erase(it);
					erased = true;
				}

				// Self or sibling removal from inside a call: waiting would wait on ourselves.
				if (std::ranges::any_of(_active, [ctx](ref<const Active> entry_) { return entry_.ctx == ctx; })) {
					return erased;
				}

				if (not isActive(handle_)) {
					return erased;
				}
			}

			// shortcut: poll with relax() instead of parking; Engine.Event cannot import the scheduler.
			for (;;) {
				concurrent::relax();

				concurrent::SpinLock lck { _mtx };
				if (not isActive(handle_)) {
					return erased;
				}
			}
		}

		/**
		 * Calls invoke_ with every listener registered at the time of the call, until it returns false.
		 */
		template <typename Invoke_>
		void forEach(Invoke_&& invoke_) {

			// Handles only: a listener not yet reached must not be kept alive by the snapshot.
			Vector<handle_type> snapshot {};

			{
				concurrent::SpinLock lck { _mtx };
				snapshot.reserve(_listener.size());
				for (const auto& entry : _listener) {
					snapshot.push_back(entry.first);
				}
			}

			const auto ctx = concurrent::executionContextId();

			for (const auto handle : snapshot) {
				// Taking the reference and registering the call happen together, so remove() sees either neither or both.
				sptr<function_type> fn {};
				{
					concurrent::SpinLock lck { _mtx };
					const auto it = _listener.find(handle);
					if (it == _listener.end()) {
						continue;
					}

					fn = it->second;
					_active.push_back(Active { ctx, handle });
				}

				const ActiveGuard guard { *this, Active { ctx, handle }, fn };
				if (not invoke_(*fn)) {
					break;
				}
			}
		}

	private:
		concurrent::SpinMutex _mtx {};
		handle_type _lhc = 0;
		std::unordered_map<handle_type, sptr<function_type>> _listener {};
		Vector<Active> _active {};

	private:
		[[nodiscard]] bool isActive(const handle_type handle_) const noexcept {
			return std::ranges::any_of(_active, [handle_](ref<const Active> entry_) { return entry_.handle == handle_; });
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
		 * @details Returns only once the listener is not running and never runs again, except when called from a
		 *	listener of this emitter on the same execution context (then the running call finishes on its own).
		 *	Calling it while holding a lock the running listener needs deadlocks.
		 *
		 * @param  handle_ The handle to remove.
		 *
		 * @returns True if the listener was registered, false otherwise.
		 */
		bool remove(cref<handle_type> handle_) {
			return _core.remove(handle_);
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
		 * @details Returns only once the listener is not running and never runs again, except when called from a
		 *	listener of this emitter on the same execution context (then the running call finishes on its own).
		 *	Calling it while holding a lock the running listener needs deadlocks.
		 *
		 * @param  handle_ The handle to remove.
		 *
		 * @returns True if the listener was registered, false otherwise.
		 */
		bool remove(cref<handle_type> handle_) {
			return _core.remove(handle_);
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
