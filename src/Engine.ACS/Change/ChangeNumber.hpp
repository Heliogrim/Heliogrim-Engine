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
	 * @param written_ clock when `number_` was last known to be exact, `now_` unless the clock jumped
	 * @returns `number_`, or `unchangedAt(now_)` if it is too old to matter
	 */
	[[nodiscard]] StoredNumber aged(
		const StoredNumber number_,
		const ChangeNumber written_,
		const ChangeNumber now_
	) noexcept;

	/**
	 * @param oldestAge_ steps a refreshed number is behind `number_` at most
	 * @returns whether `stored_` is newer than `number_`, across the wrap of the stored width
	 */
	template <std::unsigned_integral Stored_>
	[[nodiscard]] constexpr bool isAhead(const Stored_ stored_, const Stored_ number_, const u32 oldestAge_) noexcept {
		// Halfway to the wrap: a number may pass the oldest age by a step, another writer may be some steps ahead.
		return static_cast<Stored_>(number_ - stored_) >
			std::midpoint<u32>(oldestAge_, std::numeric_limits<Stored_>::max());
	}
}
