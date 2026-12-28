#pragma once

#include "ChangeClock.hpp"
#include "ChangeNumber.hpp"
#include "ChangeNumbers.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg {
	class HierarchyComponent;
}

namespace hg::engine::acs {
	/**
	 * Places for the numbers of `capacity` components. Aligned to its size, so a number leads to its page.
	 *
	 * The components of one actor form a run: neighbouring places of one group, parents before children.
	 */
	struct alignas(8192) NumberPage {
	public:
		inline constexpr static u32 groupSize = 32u;
		inline constexpr static u32 groupCount = 14u;
		inline constexpr static u32 capacity = groupSize * groupCount;

		ptr<const ChangeClock> clock = nullptr;
		// Not older than any number on the page, so a reader can skip the page.
		u64 newest = 0uLL;

		// One bit per place.
		std::array<u32, groupCount> live {};
		// The component is in no run although its actor has others, or its parent belongs to another actor.
		std::array<u32, groupCount> shared {};
		// Last place of a run.
		std::array<u32, groupCount> last {};

		// A group fills whole cache lines.
		alignas(64) std::array<ChangeNumbers, capacity> numbers {};
		std::array<ptr<HierarchyComponent>, capacity> components {};
		// Distance back to the place of the parent, 0 without one. Only set in runs of several places.
		std::array<u8, capacity> parents {};

		// Position in the store.
		u32 index = 0u;

		/** Call it from any thread, before or after the number itself is written. */
		void raise(const ChangeNumber number_) noexcept;

	public:
		[[nodiscard]] static ref<NumberPage> of(ref<ChangeNumbers> numbers_) noexcept;
	};

	static_assert(sizeof(NumberPage) == 8192uLL);
}
