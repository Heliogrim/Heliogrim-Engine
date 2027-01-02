#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::agent {
	struct PageRange {
		std::size_t begin;
		std::size_t end;
		bool hasMore;
	};

	/** The page of at most `limit_` rows that starts at row `begin_` of `size_` rows. */
	[[nodiscard]] PageRange pageAt(const std::size_t size_, const std::size_t begin_, const u32 limit_);

	/** The page after the id `after_` in ascending ids, an empty `after_` starts at the first row. */
	[[nodiscard]] PageRange pageAfter(const std::span<const String> sortedIds_, const StringView after_, const u32 limit_);
}
