#include "ShellLayout.hpp"

import std;

using namespace hg;

String editor::ui::projectIdOf(ref<const std::filesystem::path> projectRoot_) {
	auto ec = std::error_code {};
	auto path = std::filesystem::weakly_canonical(projectRoot_, ec);
	if (ec) { path = projectRoot_.lexically_normal(); }

	auto id = utf8Text(path.generic_u8string());
	while (not id.empty() && id.back() == '/') { id.pop_back(); }
	for (auto& ch : id) {
		if (ch >= 'A' && ch <= 'Z') { ch = static_cast<char>(ch - 'A' + 'a'); }
	}

	return id;
}

// shortcut: duplicates the path-to-UTF-8 conversion of the pipeline cache files, fold into the Utf8String/pathToUtf8 helper (PR #435)
String editor::ui::utf8Text(ref<const std::u8string> text_) {
	return String { reinterpret_cast<ptr<const char>>(text_.data()), text_.size() };
}
