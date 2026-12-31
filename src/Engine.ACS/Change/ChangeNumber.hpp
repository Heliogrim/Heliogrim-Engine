#pragma once

#include "StoredNumber.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	struct ChangeNumber {
	public:
		[[nodiscard]] constexpr auto operator<=>(const ChangeNumber&) const noexcept = default;

	public:
		u64 value = 0uLL;
	};

	/** A reader more than `changeWindow` closed steps behind sees every component as changed. */
	[[nodiscard]] bool isNewer(const StoredNumber changed_, const ChangeNumber seen_, const ChangeNumber now_) noexcept;

	/** Number of a component that has not changed: not newer for any reader that is within the window. */
	[[nodiscard]] StoredNumber unchangedAt(const ChangeNumber now_) noexcept;

	/**
	 * @param oldestAge_ steps a refreshed number is behind `number_` at most
	 * @returns whether `stored_` is newer than `number_`, across the wrap of the stored width
	 */
	[[nodiscard]] constexpr bool isAhead(
		const StoredNumber stored_,
		const StoredNumber number_,
		const u32 oldestAge_
	) noexcept {
		// Halfway to the wrap: a number may pass the oldest age by a step, another writer may be some steps ahead.
		return static_cast<StoredNumber>(number_ - stored_) >
			std::midpoint<u32>(oldestAge_, std::numeric_limits<StoredNumber>::max());
	}
}
