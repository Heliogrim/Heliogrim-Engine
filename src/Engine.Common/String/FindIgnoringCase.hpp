#pragma once

#include "../Optional.hpp"
#include "../String.hpp"

namespace hg {
	/* Folds ASCII only. An empty part is found at from_, a from_ past the end finds nothing. */
	[[nodiscard]] extern Opt<std::size_t> findIgnoringCase(
		const StringView text_,
		const StringView part_,
		const std::size_t from_ = 0uz
	) noexcept;
}
