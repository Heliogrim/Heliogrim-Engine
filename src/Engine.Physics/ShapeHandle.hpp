#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	/**
	 * Handle of one cached shape; the generation separates a reused slot from its previous occupant.
	 */
	struct ShapeHandle {
		u32 index = ~0u;
		u32 generation = 0u;

	public:
		[[nodiscard]] constexpr bool operator==(ref<const ShapeHandle>) const noexcept = default;
	};
}
