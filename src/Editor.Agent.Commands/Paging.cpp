#include "Paging.hpp"

import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

PageRange hg::editor::agent::pageAt(const std::size_t size_, const std::size_t begin_, const u32 limit_) {
	const auto begin = std::min(begin_, size_);
	const auto end = begin + std::min<std::size_t>(limit_, size_ - begin);
	return PageRange { begin, end, end < size_ };
}

PageRange hg::editor::agent::pageAfter(
	const std::span<const String> sortedIds_,
	const StringView after_,
	const u32 limit_
) {
	auto begin = std::size_t { 0uLL };
	if (not after_.empty()) {
		begin = std::ranges::upper_bound(sortedIds_, after_, {}, [](ref<const String> id_) { return StringView { id_ }; }) -
			sortedIds_.begin();
	}
	return pageAt(sortedIds_.size(), begin, limit_);
}
