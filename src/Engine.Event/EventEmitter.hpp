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
	 *	call on() or remove() on its own emitter.
	 */
	template <typename FunctionType_>
	class EmitterCore {
	public:
		using handle_type = EventEmitter::handle_type;
		using function_type = FunctionType_;

	private:
		struct Entry {
			handle_type handle;
			sptr<function_type> fn;
		};

	public:
		EmitterCore() = default;

		EmitterCore(ref<const EmitterCore>) = delete;

		~EmitterCore() = default;

	public:
		[[nodiscard]] handle_type on(mref<function_type> fnc_) {
			auto fn = make_sptr<function_type>(std::move(fnc_));

			concurrent::SpinLock lck { _mtx };
			const auto handle = ++_lhc;
			_listener.emplace(handle, std::move(fn));
			return handle;
		}

		bool remove(const handle_type handle_) {
			sptr<function_type> dead {};

			concurrent::SpinLock lck { _mtx };
			const auto it = _listener.find(handle_);
			if (it == _listener.end()) {
				return false;
			}

			dead = std::move(it->second);
			_listener.erase(it);
			return true;
		}

		/**
		 * Calls invoke_ with every listener registered at the time of the call, until it returns false.
		 */
		template <typename Invoke_>
		void forEach(Invoke_&& invoke_) {
			Vector<Entry> snapshot {};

			{
				concurrent::SpinLock lck { _mtx };
				snapshot.reserve(_listener.size());
				for (const auto& [handle, fn] : _listener) {
					snapshot.push_back(Entry { handle, fn });
				}
			}

			for (auto& entry : snapshot) {
				{
					concurrent::SpinLock lck { _mtx };
					if (not _listener.contains(entry.handle)) {
						continue;
					}
				}

				const auto proceed = invoke_(*entry.fn);

				// Drop our reference before moving on, the listener's state must not outlive its call by the snapshot.
				entry.fn.reset();

				if (not proceed) {
					break;
				}
			}
		}

	private:
		concurrent::SpinMutex _mtx {};
		handle_type _lhc = 0;
		std::unordered_map<handle_type, sptr<function_type>> _listener {};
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
