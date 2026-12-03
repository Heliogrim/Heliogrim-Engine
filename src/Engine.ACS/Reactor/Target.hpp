#pragma once

#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class Actor;
}

namespace hg::engine::acs {
	class Registry;
	struct MessageInfo;
	struct ResolvedComponent;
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
	public:
		[[nodiscard]] constexpr bool operator==(const Target&) const noexcept = default;

	public:
		Handle handle;

	public:
		[[nodiscard]] constexpr TargetKind kind() const noexcept {
			return TargetKind::eActor;
		}

		/**
		 * Applied method, sent through the current SendScope (defined in Send.hpp). Arguments are converted to the method's parameter types.
		 * D3: `&D::inheritedMethod` has type `B::*` and routes to component B (exact match).
		 */
		template <typename C_, typename... Args_, typename... Given_>
		void send(void (C_::* const method_)(Args_...), Given_&&... args_) const;

		/** Consumed message. */
		template <typename M_>
		void send(ref<const M_> message_) const;

		/** Op_ must be the operation the field was registered with [32]. */
		template <typename Op_ = Sum, typename C_, typename V_>
		void accumulate(V_ C_::* const field_, const std::type_identity_t<V_> value_) const;

		/** True if resolveTarget finds the component by shape [17, 40]; defined in Send.hpp. */
		template <typename C_, typename... Args_>
		[[nodiscard]] bool answers(void (C_::* const method_)(Args_...), ref<const Registry> registry_) const;
	};

	static_assert(sizeof(Target) == 16uLL);
	static_assert(std::is_trivially_copyable_v<Target>);

	/** Target { registry_.handleOf(actor_) }; Target {} for an actor without a key or in volatileDomain [54]. */
	[[nodiscard]] Target targetOf(ref<const Registry> registry_, ref<const Actor> actor_) noexcept;

	/** target_ with its location replaced by the one in moved_ [51]; unchanged if not moved. */
	[[nodiscard]] Target rekeyed(Target target_, ref<const MoveMap> moved_) noexcept;

	/** The registry-backed ComponentResolver: exact type match for the component_-th component of the message's type (D3). */
	[[nodiscard]] ResolvedComponent resolveTarget(
		ref<const Registry> registry_,
		const Target subject_,
		ref<const MessageInfo> message_,
		const u16 component_
	) noexcept;
}
