#pragma once

#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	struct Sum;

	/**
	 * eInstance is reserved for the promotion plan [17].
	 */
	enum class TargetKind : u8 {
		eActor = 0,
		eInstance = 1
	};

	/**
	 * The bare actor key [42, 52]; its own type, never an alias of Handle (D6), so a later instance form leaves keys alone.
	 */
	struct Target {
		Handle handle;

		[[nodiscard]] constexpr TargetKind kind() const noexcept {
			return TargetKind::eActor;
		}

		[[nodiscard]] constexpr bool operator==(const Target&) const noexcept = default;

		/**
		 * Applied method, sent through the current SendScope (defined in Send.hpp). Arguments are converted to the method's parameter types.
		 * D3: `&D::inheritedMethod` has type `B::*` and routes to component B (exact match).
		 */
		template <typename C_, typename... Args_, typename... Given_>
		void send(void (C_::*method_)(Args_...), Given_&&... args_) const;

		/** Consumed message. */
		template <typename M_>
		void send(ref<const M_> message_) const;

		/** Op_ must be the operation the field was registered with [32]. */
		template <typename Op_ = Sum, typename C_, typename V_>
		void accumulate(V_ C_::* field_, std::type_identity_t<V_> value_) const;
	};

	static_assert(sizeof(Target) == 16uLL);
}
