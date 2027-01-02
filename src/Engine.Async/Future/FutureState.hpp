#pragma once

#include "Broken.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg {
	struct Pending {};

	template <typename T_>
	struct Resolved {
		T_ value;
	};

	template <>
	struct Resolved<void> {};

	template <typename E_>
	struct Failed {
		Fail<E_> error;
	};

	namespace detail {
		inline constexpr u8 eNone = 0;
		inline constexpr u8 eStored = 1;
		inline constexpr u8 eClaimed = 2;

		template <typename T_, typename E_>
		class FutureState :
			public ArcFromThis<FutureState<T_, E_>> {
		public:
			engine::scheduler::Signal done;
			Variant<Pending, Resolved<T_>, Failed<E_>> slot;
			std::atomic<u8> contState { eNone };
			// The successor's work, stored by then() on this (predecessor) state.
			UniqueFn<void(ref<FutureState>)> cont;

			engine::scheduler::Lane lane = engine::scheduler::Lane::eFrame;
			engine::scheduler::CacheGroup cacheGroup = engine::scheduler::CacheGroup::eFirst;

			// The cell of the continuation producing this state; null for promise and ready states.
			Arci<engine::scheduler::BoostCell> producer;

			// The cell the stored continuation produces into, written before cont is published; null runs cont inline.
			Arci<engine::scheduler::BoostCell> contCell;
		};
	}
}
