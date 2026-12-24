module;

#include <algorithm>
#include <format>
#include <iterator>
#include <numeric>
#include <span>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

module Engine.Cli;

import Engine.Common;

import :Text;

using namespace hg::engine::cli;
using namespace hg;

namespace {
	[[nodiscard]] size_t editDistance(const StringView lhs_, const StringView rhs_);
}

void hg::engine::cli::appendJoined(ref<String> list_, const StringView item_, const StringView separator_) {
	if (not list_.empty()) {
		list_.append(separator_);
	}
	list_.append(item_);
}

String hg::engine::cli::escaped(const StringView text_) {
	auto result = String {};
	for (auto i = String::size_type { 0 }; i < text_.size();) {
		auto next = i;
		const auto codePoint = decodeUtf8(text_, next);
		const auto sequence = text_.substr(i, next - i);
		i = next;

		// a real U+FFFD is three bytes long
		const auto invalid = codePoint == utf8Replacement && sequence.size() == 1;
		const auto control = codePoint < 0x20 || (codePoint >= 0x7F && codePoint <= 0x9F);

		if (not invalid && not control) {
			result.append(sequence);
			continue;
		}

		for (const auto byte : sequence) {
			std::format_to(std::back_inserter(result), "\\x{:02X}", static_cast<u8>(byte));
		}
	}
	return result;
}

Opt<StringView> hg::engine::cli::nearest(const StringView given_, const std::span<const StringView> known_) {
	auto best = Opt<StringView> {};
	auto bestDistance = size_t { 3 };
	for (const auto name : known_) {
		// the length gap bounds the distance, which also keeps huge arguments cheap
		if (given_.size() > name.size() + 2 || name.size() > given_.size() + 2) {
			continue;
		}

		// as many edits as a name has characters would match any short name
		const auto distance = editDistance(given_, name);
		if (distance < bestDistance && distance < given_.size() && distance < name.size()) {
			best = name;
			bestDistance = distance;
		}
	}
	return best;
}

/**/

namespace {
	size_t editDistance(const StringView lhs_, const StringView rhs_) {
		auto row = Vector<size_t>(rhs_.size() + 1);
		std::iota(row.begin(), row.end(), size_t { 0 });

		for (auto i = size_t { 1 }; i <= lhs_.size(); ++i) {
			auto diagonal = std::exchange(row[0], i);
			for (auto j = size_t { 1 }; j <= rhs_.size(); ++j) {
				const auto substituted = diagonal + (lhs_[i - 1] == rhs_[j - 1] ? 0 : 1);
				diagonal = std::exchange(row[j], std::min({ row[j] + 1, row[j - 1] + 1, substituted }));
			}
		}
		return row.back();
	}
}
