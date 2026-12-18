#pragma once

#include <assert.h>
#include <Engine.Common/__macro.hpp>

#include "EventEmitter.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Async;
import Engine.Common;
#endif

namespace hg {
	/*
	namespace {

	    template <IsStatelessEvent EventType_>
	    struct GlobalStatelessEventExecutor :
	        public StatelessEventExecutor<EventType_> {
	        FORCE_INLINE void operator()(cref<std::function<void(cref<EventType_>)>> fnc_, cref<EventType_> event_) {
	            hg::engine::Scheduler::get().exec(hg::engine::scheduler::task::make_task([&]() {
	                fnc_(event_);
	            }));
	        }
	    };

	};
	 */

	class GlobalEventEmitter {
	public:
		using value_type = GlobalEventEmitter;
		using reference_type = ref<value_type>;
		using const_reference_type = cref<value_type>;

		template <IsStatefulEvent EventType_>
		using stateful_emitter_type = StatefulEventEmitterBase<EventType_>;

		template <IsStatelessEvent EventType_>
		using stateless_emitter_type = StatelessEventEmitterBase<
			EventType_
			// TODO: GlobalStatelessEventExecutor<EventType_>
		>;

	public:
		/**
		 * Default constructor
		 *
		 * @author Julius
		 * @date 07.10.2021
		 */
		GlobalEventEmitter() noexcept;

		/**
		 * Copy Constructor
		 *
		 * @author Julius
		 * @date 16.10.2021
		 */
		GlobalEventEmitter(const_reference_type) = delete;

		/**
		 * Move Constructor
		 *
		 * @author Julius
		 * @date 16.10.2021
		 */
		GlobalEventEmitter(mref<value_type>) noexcept = delete;

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 07.10.2021
		 */
		~GlobalEventEmitter() noexcept;

	public:
		/**
		 * Copy Assignment operator
		 *
		 * @author Julius
		 * @date 16.10.2021
		 *
		 * @returns A shallow copy of this.
		 */
		reference_type operator=(const_reference_type) = delete;

		/**
		 * Move Assignment operator
		 *
		 * @author Julius
		 * @date 16.10.2021
		 *
		 * @returns A shallow copy of this.
		 */
		reference_type operator=(mref<value_type>) noexcept = delete;

	private:
		/**
		 * Tidies this up
		 *
		 * @author Julius
		 * @date 07.10.2021
		 */
		void tidy() noexcept;

	private:
		/**
		 * Guards the map only; every emitter guards its own listeners and is never erased before tidy()
		 */
		mutable concurrent::SpinMutex _mapMtx;
		/** The emitter */
		DenseMap<event_type_id, ptr<EventEmitter>> _emitter;

	private:
		template <typename Emitter_>
		[[nodiscard]] ptr<Emitter_> lookup(const event_type_id typeId_) const noexcept {
			return withLock(
				_mapMtx,
				[&] {
					const auto it = _emitter.find(typeId_);
					return it == _emitter.end() ? nullptr : static_cast<ptr<Emitter_>>(it->second);
				}
			);
		}

		template <typename Emitter_>
		[[nodiscard]] ptr<Emitter_> lookupOrCreate(const event_type_id typeId_) {
			if (const auto found = lookup<Emitter_>(typeId_)) {
				return found;
			}

			// Allocate the emitter outside the lock; the owner frees it if another thread registered the type first or insert throws.
			// The map insert itself may still allocate under the lock.
			auto created = make_uptr<Emitter_>();

			return withLock(
				_mapMtx,
				[&] {
					const auto it = _emitter.find(typeId_);
					if (it != _emitter.end()) {
						return static_cast<ptr<Emitter_>>(it->second);
					}

					const auto result = _emitter.insert(std::make_pair(typeId_, static_cast<ptr<EventEmitter>>(created.get())));
					::hg::assertd(result.second);// "Insert should succeed"

					return static_cast<ptr<Emitter_>>(created.release());
				}
			);
		}

	public:
		template <IsStatefulEvent EventType_>
		void emit(ref<EventType_> event_) const {

			const auto emitter = lookup<stateful_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(event_);
		}

		template <IsStatefulEvent EventType_> requires std::is_trivially_default_constructible_v<EventType_>
		void emit() const {

			const auto emitter = lookup<stateful_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(EventType_ {});
		}

		template <IsStatefulEvent EventType_, typename Arg0_, typename... Args_> requires std::is_constructible_v<
			EventType_, Arg0_, Args_...>
		void emit(Arg0_&& arg0_, Args_&&... args_) const {

			const auto emitter = lookup<stateful_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(
				EventType_ {
					std::forward<Arg0_>(arg0_),
					std::forward<Args_>(args_)...
				}
			);
		}

		template <IsStatelessEvent EventType_>
		void emit(cref<EventType_> event_) const {

			const auto emitter = lookup<stateless_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(event_);
		}

		template <IsStatelessEvent EventType_> requires std::is_trivially_default_constructible_v<EventType_>
		void emit() const {

			const auto emitter = lookup<stateless_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(EventType_ {});
		}

		template <IsStatelessEvent EventType_, typename Arg0_, typename... Args_> requires std::is_constructible_v<
			EventType_, Arg0_, Args_...>
		void emit(Arg0_&& arg0_, Args_&&... args_) const {

			const auto emitter = lookup<stateless_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->emit(
				EventType_ {
					std::forward<Arg0_>(arg0_),
					std::forward<Args_>(args_)...
				}
			);
		}

		template <IsEvent EventType_>
		void emit(ptr<EventType_> event_) const {

			if constexpr (IsStatefulEvent<EventType_>) {
				emit<EventType_>(static_cast<ref<EventType_>>(*event_));
			} else {
				emit<EventType_>(static_cast<cref<EventType_>>(*event_));
			}
		}

	public:
		template <IsStatefulEvent EventType_>
		typename stateful_emitter_type<EventType_>::handle_type on(
			mref<typename stateful_emitter_type<EventType_>::function_type> fnc_
		) {

			const auto emitter = lookupOrCreate<stateful_emitter_type<EventType_>>(EventType_::typeId);

			return emitter->on(
				std::forward<typename stateful_emitter_type<EventType_>::function_type>(fnc_)
			);
		}

		template <IsStatelessEvent EventType_>
		typename stateless_emitter_type<EventType_>::handle_type on(
			mref<typename stateless_emitter_type<EventType_>::function_type> fnc_
		) {

			const auto emitter = lookupOrCreate<stateless_emitter_type<EventType_>>(EventType_::typeId);

			return emitter->on(
				std::forward<typename stateless_emitter_type<EventType_>::function_type>(fnc_)
			);
		}

	public:
		template <IsStatefulEvent EventType_>
		bool remove(cref<typename stateful_emitter_type<EventType_>::handle_type> handle_) noexcept {

			const auto emitter = lookup<stateful_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return false;
			}

			return emitter->remove(handle_);
		}

		template <IsStatelessEvent EventType_>
		bool remove(cref<typename stateless_emitter_type<EventType_>::handle_type> handle_) noexcept {

			const auto emitter = lookup<stateless_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return false;
			}

			return emitter->remove(handle_);
		}

		template <IsStatefulEvent EventType_>
		void waitIdle(ref<const typename stateful_emitter_type<EventType_>::handle_type> handle_) noexcept {

			const auto emitter = lookup<stateful_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->waitIdle(handle_);
		}

		template <IsStatelessEvent EventType_>
		void waitIdle(ref<const typename stateless_emitter_type<EventType_>::handle_type> handle_) noexcept {

			const auto emitter = lookup<stateless_emitter_type<EventType_>>(EventType_::typeId);
			if (emitter == nullptr) {
				return;
			}

			emitter->waitIdle(handle_);
		}
	};
}
