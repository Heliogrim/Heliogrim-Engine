#pragma once

#include <xmmintrin.h>
#include <Engine.Common/__macro.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	/** Hints the caches to fetch `lines_` cache lines from `from_` on. */
	template <typename Type_>
	void prefetch(const ptr<const Type_> from_, const std::size_t lines_) noexcept {
		const auto* const bytes = reinterpret_cast<ptr<const char>>(from_);
		for (auto line = 0uLL; line < lines_; ++line) {
			_mm_prefetch(bytes + line * CACHE_LINE_SIZE, _MM_HINT_T0);
		}
	}
}
