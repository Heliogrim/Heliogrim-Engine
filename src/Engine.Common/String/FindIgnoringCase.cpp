#include "FindIgnoringCase.hpp"

import Engine.Common;
import std;

using namespace hg;

Opt<std::size_t> hg::findIgnoringCase(
	const StringView text_,
	const StringView part_,
	const std::size_t from_
) noexcept {
	if (from_ > text_.size()) {
		return None;
	}

	// shortcut: folds ASCII only, names in the editor are not localised
	// Note: By hand, std::tolower follows the C locale
	const auto lower = [](const char chr_) { return chr_ >= 'A' && chr_ <= 'Z' ? static_cast<char>(chr_ + 32) : chr_; };
	const auto rest = text_.substr(from_);
	const auto found = std::ranges::search(rest, part_, {}, lower, lower);
	if (found.empty() && not part_.empty()) {
		return None;
	}

	return SomeVal<std::size_t>(from_ + static_cast<std::size_t>(found.begin() - rest.begin()));
}
