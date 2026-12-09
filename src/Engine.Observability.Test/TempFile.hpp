#pragma once

import std;
import Engine.Common;

namespace hg::test {
/* Removes the file on scope exit, also when an assertion returns early. */
struct TempFile {
	std::filesystem::path path;

	explicit TempFile(const std::string_view name_) :
		path(std::filesystem::temp_directory_path() / std::format("hg_obs_{}.hgtrace", name_)) {
		std::filesystem::remove(path);
	}

	~TempFile() {
		std::error_code ec {};
		std::filesystem::remove(path, ec);
	}

	String bytes() const {
		std::ifstream in { path, std::ios::binary };
		return String { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
	}
};
}
