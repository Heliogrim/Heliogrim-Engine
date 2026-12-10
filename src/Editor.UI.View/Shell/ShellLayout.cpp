#include "ShellLayout.hpp"

import std;

using namespace hg;

String editor::ui::projectIdOf(ref<const std::filesystem::path> projectRoot_) {
	auto ec = std::error_code {};
	auto path = std::filesystem::weakly_canonical(projectRoot_, ec);
	if (ec) { path = projectRoot_.lexically_normal(); }

	// string() throws on MSVC for paths outside the ANSI code page; UTF-8 does not
	const auto utf8 = path.generic_u8string();
	auto id = String { reinterpret_cast<ptr<const char>>(utf8.data()), utf8.size() };
	while (not id.empty() && id.back() == '/') { id.pop_back(); }
	for (auto& ch : id) {
		if (ch >= 'A' && ch <= 'Z') { ch = static_cast<char>(ch - 'A' + 'a'); }
	}
	return id;
}
