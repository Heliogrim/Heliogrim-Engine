#pragma once

#include "../String.hpp"

namespace hg {
	/* Without the characters of set_ at both ends, empty if there is nothing else. */
	[[nodiscard]] constexpr StringView trimmed(const StringView text_, const StringView set_ = " \t") noexcept {
		const auto first = text_.find_first_not_of(set_);
		if (first == StringView::npos) {
			return {};
		}

		return text_.substr(first, text_.find_last_not_of(set_) - first + 1uz);
	}
}
