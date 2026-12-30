#pragma once

#include "ChangeClock.hpp"
#include "ChangeNumber.hpp"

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
		inline constexpr static u32 groupCount =
			(8192u - 128u) / (groupSize * (2u * sizeof(StoredNumber) + 9u) + 3u * sizeof(u32));
		inline constexpr static u32 capacity = groupSize * groupCount;

		// Transform numbers of the group, then its render numbers.
		using GroupNumbers = std::array<StoredNumber, 2u * groupSize>;

		ptr<const ChangeClock> clock = nullptr;
		// Not older than any change on the page, so a reader can skip the page.
		u64 newest = 0uLL;
		// Position in the store.
		u32 index = 0u;

		// Not older than any number of the group, so a reader can skip it. One per group, `groupCount` are used.
		alignas(64) std::array<StoredNumber, groupSize> newestIn {};

		// A group fills whole cache lines.
		alignas(64) std::array<GroupNumbers, groupCount> numbers {};
		std::array<ptr<HierarchyComponent>, capacity> components {};
		// Distance back to the place of the parent, 0 without one. Only set in runs of several places.
		std::array<u8, capacity> parents {};
		// One bit per place.
		std::array<u32, groupCount> live {};
		// The component is in no run although its actor has others, or its parent belongs to another actor.
		std::array<u32, groupCount> shared {};
		// Last place of a run.
		std::array<u32, groupCount> last {};

		/** Call it from any thread, before the number itself is written. */
		void raise(const u32 group_, const ChangeNumber number_) noexcept;

		/** @returns the position of a number of this page, counted in numbers */
		[[nodiscard]] u32 offsetOf(const ptr<const StoredNumber> number_) const noexcept {
			const auto bytes = reinterpret_cast<std::uintptr_t>(number_) - reinterpret_cast<std::uintptr_t>(&numbers);
			return static_cast<u32>(bytes / sizeof(StoredNumber));
		}

		/** @returns the group of a number of this page */
		[[nodiscard]] u32 groupOf(const ptr<const StoredNumber> number_) const noexcept;

	public:
		[[nodiscard]] static ref<NumberPage> of(ref<StoredNumber> number_) noexcept;
	};

	static_assert(sizeof(NumberPage) == 8192uLL);
	static_assert(NumberPage::groupCount <= NumberPage::groupSize);
}
