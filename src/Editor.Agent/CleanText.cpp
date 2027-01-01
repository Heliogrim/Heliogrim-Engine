#include <filesystem>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "CleanText.hpp"

import Engine.Common;
import std;

using namespace hg::editor::agent;
using namespace hg;

namespace {
	[[nodiscard]] bool isHidden(const u32 codePoint_) noexcept;
}

String hg::editor::agent::cleanText(const StringView text_, const String::size_type maxBytes_) {

	String out {};
	for (String::size_type offset = 0; offset < text_.size();) {

		const auto codePoint = decodeUtf8(text_, offset);
		if (isHidden(codePoint)) {
			continue;
		}

		const auto size = out.size();
		appendUtf8(out, codePoint);
		if (out.size() > maxBytes_) {
			out.resize(size);
			out += "[cut]";
			break;
		}
	}
	return out;
}

/**/

namespace {
	bool isHidden(const u32 codePoint_) noexcept {
		// controls, then the default-ignorable and bidirectional code points of Unicode
		constexpr std::pair<u32, u32> ranges[] {
			{ 0x0000, 0x001F }, { 0x007F, 0x009F }, { 0x00AD, 0x00AD }, { 0x034F, 0x034F }, { 0x061C, 0x061C },
			{ 0x115F, 0x1160 }, { 0x17B4, 0x17B5 }, { 0x180B, 0x180F }, { 0x200B, 0x200F }, { 0x2028, 0x202E },
			{ 0x2060, 0x206F }, { 0x3164, 0x3164 }, { 0xFE00, 0xFE0F }, { 0xFEFF, 0xFEFF }, { 0xFFA0, 0xFFA0 },
			{ 0xFFF0, 0xFFFB }, { 0x1BCA0, 0x1BCA3 }, { 0x1D173, 0x1D17A }, { 0xE0000, 0xE0FFF }
		};
		return std::ranges::any_of(ranges, [codePoint_](const auto& range_) {
			return codePoint_ >= range_.first && codePoint_ <= range_.second;
		});
	}
}
