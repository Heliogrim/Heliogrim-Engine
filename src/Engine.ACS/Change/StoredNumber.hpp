#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	// Width of a stored change number is decided here only.
	using StoredNumber = u16;

	// Closed steps a reader may be behind and still get only what changed.
	inline constexpr u32 changeWindow = 256u;

	// Every page is refreshed once in so many steps.
	inline constexpr u32 ageInterval = 16'384u;

	// A refreshed number is `changeWindow + 1` old and grows for `ageInterval` steps until its next refresh.
	// The room above is shared by late refreshes and writers ahead, see `isAhead`.
	static_assert(changeWindow + 1u + ageInterval + 8u <= std::numeric_limits<StoredNumber>::max());
}
