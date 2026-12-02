#pragma once

#include "../Handle/Handle.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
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
	};

	static_assert(sizeof(Target) == 16uLL);
}
